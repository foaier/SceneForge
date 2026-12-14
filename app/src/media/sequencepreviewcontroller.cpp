#include "sequencepreviewcontroller.h"
#include "sequencepicturecache.h"
#include "sequencemulticamview.h"
#include "../project/projectcontroller.h"
#include "../project/shotmediaasset.h"
#include "../project/sequencesubtitles.h"
#include "../project/sequenceinputs.h"
#include "frametime.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QStringList>
#include <cmath>
#include <algorithm>

namespace sceneforge::media {
namespace {
bool preparePlan(project::ProjectController* projects, const QVariantMap& baseline, double first, double last, int dimension,
    project::ProjectInfo* info, project::ProjectDraft* draft, SequencePreviewPlan* plan, QString* error, const QString& multicamGroupId)
{
    if (!std::isfinite(first) || !std::isfinite(last) || std::floor(first) != first || std::floor(last) != last
        || first < 0 || first > 86400LL * 240 || last < -1 || last > 86400LL * 240) {
        *error = QStringLiteral("请输入非负整数帧区间；结束留空表示实际剪辑末尾。"); return false;
    }
    if (!projects->captureEditSequence(baseline, info, draft, error)) return false;
    const auto version = baseline.value("sequence").toMap().value("versionId").toString();
    for (const auto& sequence : draft->editSequences) if (sequence.versionId == version)
        return makeSequencePreviewPlan(sequence, qint64(first), qint64(last), dimension, plan, error, multicamGroupId);
    *error = QStringLiteral("请选择已有剪辑版本。"); return false;
}
}
SequencePreviewController::SequencePreviewController(project::ProjectController* projects, QObject* parent, SequencePreviewWorkers workers)
    : QObject(parent), m_projects(projects), m_workers(std::move(workers))
{
    const QDir root(QCoreApplication::applicationDirPath());
    connect(this, &SequencePreviewController::frameChanged, this, [this] { m_scopes.setFrame(m_frame); });
    if (m_workers.probe.isEmpty()) m_workers.probe = root.filePath("media-probe/SceneForgeMediaProbeWorker.exe");
    if (m_workers.mix.isEmpty()) m_workers.mix = root.filePath("sequence-engine/SceneForgeSequenceWorker.exe");
    if (m_workers.picture.isEmpty()) m_workers.picture = root.filePath("sequence-video/SceneForgePictureWorker.exe");
    m_refresh.setInterval(16); m_timeout.setSingleShot(true); m_timeout.setInterval(300000);
    connect(&m_refresh, &QTimer::timeout, this, [this] {
        if (!busy() || m_invalidated || m_cancelled->load()) return;
        const auto frame = m_frames->state();
        if (frame.revision != m_frame.revision) {
            m_frame = frame;
            if (m_frame.videoFrame == m_requestedFrame) m_requestedFrame = -1;
            emit frameChanged();
        }
    });
    connect(&m_timeout, &QTimer::timeout, this, [this] { m_timedOut = true; cancel(); });
    connect(this, &SequencePreviewController::phaseRequested, this, [this](const QString& phase) {
        if (!busy() || m_invalidated || m_cancelled->load()) return;
        m_status = phase;
        if (phase == "playing" || phase == "paused") {
            m_status = m_paused->load() ? "paused" : "playing";
            m_timeout.stop(); m_message = QStringLiteral("可定位、逐帧或循环查看已准备区间；声音随新位置重新开始。");
        } else {
            m_timeout.start(); m_message = phase == "verifying" ? QStringLiteral("播放结束，正在复核预览副本与原件…")
                : QStringLiteral("正在核验来源、混音和准备画面副本，可取消…");
        }
        emit changed();
    }, Qt::QueuedConnection);
    connect(projects, &project::ProjectController::draftChanged, this, &SequencePreviewController::contextChanged);
    connect(projects, &project::ProjectController::projectChanged, this, &SequencePreviewController::contextChanged);
    connect(projects, &project::ProjectController::episodeChanged, this, &SequencePreviewController::contextChanged);
}
SequencePreviewController::~SequencePreviewController()
{
    if (m_thread) { m_cancelled->store(true); m_thread->wait(); delete m_thread; m_projects->endAudioIo(); }
}
QVariantMap SequencePreviewController::plan(const QVariantMap& baseline, double first, double last, int dimension, const QString& multicamGroupId) const
{
    project::ProjectInfo info; project::ProjectDraft draft; SequencePreviewPlan prepared; QString error;
    if (!preparePlan(m_projects, baseline, first, last, dimension, &info, &draft, &prepared, &error, multicamGroupId)) return {{"ready", false}, {"error", error}};
    const auto rate = baseline.value("sequence").toMap().value("frameRate").toMap();
    auto result = sequencePreviewPlanView(prepared, {rate.value("numerator").toInt(), rate.value("denominator").toInt()});
    project::SequenceInputPlan inputs;
    if (!project::collectSequenceInputs(draft, baseline.value("sequence").toMap().value("versionId").toString(), &inputs, &error))
        return {{"ready", false}, {"error", error}};
    QVariantList issues;
    for (const auto& issue : inputs.issues) issues.append(QVariantMap{{"clipId", issue.clipId}, {"code", issue.code}, {"message", issue.message}});
    result.insert("sourceIssues", issues); result.insert("duckedClips", multicamGroupId.isEmpty() ? inputs.duckedClipIds.size() : 0);
    QVariantList missingMediaIssues;
    const auto appendUnavailableMedia = [&](const QString& trackId, const QString& trackName, const QString& clipId,
            const QString& assetId, const QString& mediaType, qint64 sequenceFrame) {
        const auto asset = std::find_if(inputs.assets.cbegin(), inputs.assets.cend(), [&](const auto& item) { return item.id == assetId; });
        if (asset == inputs.assets.cend() || !project::shotMediaAssetFile(info.path, *asset).isEmpty()) return;
        const QFileInfo storedFile(QDir(info.path).filePath(asset->relativePath));
        const bool existsAsFile = storedFile.exists() && storedFile.isFile();
        const QString status = existsAsFile ? QStringLiteral("size_changed") : QStringLiteral("missing");
        const QString message = existsAsFile
            ? QStringLiteral("素材大小已变化：%1（登记 %2 字节，当前 %3 字节）。").arg(asset->sourceName).arg(asset->fileSize).arg(storedFile.size())
            : QStringLiteral("素材文件缺失：%1（登记 %2 字节）。").arg(asset->sourceName).arg(asset->fileSize);
        missingMediaIssues.append(QVariantMap{{"clipId", clipId}, {"trackId", trackId}, {"trackName", trackName},
            {"assetId", assetId}, {"assetName", asset->sourceName}, {"mediaType", mediaType},
            {"sequenceFrame", sequenceFrame}, {"status", status}, {"message", message}});
    };
    const FrameTime sequenceClock(inputs.sequence.frameRate);
    for (const auto& track : inputs.sequence.videoTracks) for (const auto& clip : track.clips)
        appendUnavailableMedia(track.id, track.name, clip.id, clip.source.assetId, QStringLiteral("video"), clip.startFrame);
    for (const auto& track : inputs.sequence.audioTracks) for (const auto& clip : track.clips)
        appendUnavailableMedia(track.id, track.name, clip.id, clip.source.assetId, QStringLiteral("audio"), sequenceClock.frameAtSample(clip.startSample, 48000));
    result.insert("missingMediaIssues", missingMediaIssues);
    if (!multicamGroupId.isEmpty()) {
        SequenceMulticamView view;
        if (!resolveSequenceMulticamView(inputs.sequence, multicamGroupId, &view, &error)) return {{"ready", false}, {"error", error}};
        QVariantList tiles;
        for (int index = 0; index <= view.cameraIds.size(); ++index) {
            const auto tile = sequenceMulticamTile(view, prepared.displaySize, index);
            tiles.append(QVariantMap{{"label", index < view.cameraIds.size() ? QStringLiteral("机位 %1").arg(index + 1) : QStringLiteral("选段输出")},
                {"cameraId", index < view.cameraIds.size() ? view.cameraIds[index] : QString{}},
                {"x", tile.x()}, {"y", tile.y()}, {"width", tile.width()}, {"height", tile.height()}});
        }
        result.insert("multicam", QVariantMap{{"name", view.name}, {"audioId", view.audioId}, {"tiles", tiles}});
        result.insert("subtitles", QVariantMap{{"ready", true}}); return result;
    }
    result.insert("fontRendering", !inputs.subtitles.isEmpty() || project::sequenceGraphicsUseFonts(inputs.sequence.graphicTracks));
    for (const auto& sequence : draft.editSequences) if (sequence.versionId == baseline.value("sequence").toMap().value("versionId").toString())
        result.insert("subtitles", project::sequenceSubtitleSelection(draft, sequence, prepared.firstSample, prepared.endSample));
    if (!result.value("subtitles").toMap().value("ready").toBool())
        return {{"ready", false}, {"error", result.value("subtitles").toMap().value("error")}};
    return result;
}
bool SequencePreviewController::start(const QVariantMap& baseline, double first, double last, int dimension, bool reuseCache, bool useVideoProxies,
    const QString& multicamGroupId, bool bypassAudioEffects)
{ return startWithConsent(baseline, first, last, dimension, reuseCache, {}, useVideoProxies, multicamGroupId, bypassAudioEffects); }
bool SequencePreviewController::confirmLimited(const QString& digest, bool accepted)
{
    if (busy() || m_status != "confirmation_required" || !accepted || digest.isEmpty()
        || digest != m_report.value("compatibility").toMap().value("digest").toString()) return false;
    const auto baseline = m_baseline;
    const auto multicamGroupId = m_multicamGroupId;
    return startWithConsent(baseline, double(m_firstFrame), double(m_endFrame), m_maximumDimension, m_reuseCache, digest,
        m_useVideoProxies, multicamGroupId, m_bypassAudioEffects);
}
bool SequencePreviewController::applyFindingReviewStatuses()
{
    QStringList ids;
    auto audio = m_report.value(QStringLiteral("audioSignalAnalysis")).toMap();
    auto audioFindings = audio.value(QStringLiteral("findings")).toList();
    auto video = m_report.value(QStringLiteral("videoFrameAnalysis")).toMap();
    auto videoFindings = video.value(QStringLiteral("findings")).toList();
    for (const auto& value : audioFindings) ids.append(value.toMap().value(QStringLiteral("id")).toString());
    for (const auto& value : videoFindings) ids.append(value.toMap().value(QStringLiteral("id")).toString());
    ids.removeAll(QString{});
    if (ids.isEmpty()) return true;
    const auto response = m_projects->sequenceFindingReviewStatuses(ids);
    if (!response.value(QStringLiteral("ready")).toBool()) {
        m_report.insert(QStringLiteral("reviewError"), response.value(QStringLiteral("error")));
        return false;
    }
    const auto statuses = response.value(QStringLiteral("statuses")).toMap();
    const auto apply = [&statuses](QVariantList* findings) {
        for (auto& value : *findings) {
            auto finding = value.toMap();
            const auto review = statuses.value(finding.value(QStringLiteral("id")).toString()).toMap();
            finding.insert(QStringLiteral("reviewStatus"), review.value(QStringLiteral("status")).toString());
            finding.insert(QStringLiteral("reviewReason"), review.value(QStringLiteral("reviewReason")).toString());
            value = finding;
        }
    };
    apply(&audioFindings); apply(&videoFindings);
    audio.insert(QStringLiteral("findings"), audioFindings);
    video.insert(QStringLiteral("findings"), videoFindings);
    m_report.insert(QStringLiteral("audioSignalAnalysis"), audio);
    m_report.insert(QStringLiteral("videoFrameAnalysis"), video);
    m_report.remove(QStringLiteral("reviewError"));
    return true;
}

bool SequencePreviewController::setFindingReview(const QString& findingId, const QString& status, const QString& reason)
{
    if (busy() || m_invalidated || !m_report.value(QStringLiteral("playbackCompleted")).toBool()) return false;
    return setFindingReviewForVersion(m_baseline, findingId, status, reason);
}

bool SequencePreviewController::setFindingReviewForVersion(const QVariantMap& baseline, const QString& findingId,
    const QString& status, const QString& reason)
{
    if (busy() || baseline.isEmpty()) return false;
    if (!m_projects->setSequenceFindingReviewStatus(baseline, findingId, status, reason)) {
        m_message = m_projects->errorMessage(); emit changed(); return false;
    }
    const auto identity = baseline.value(QStringLiteral("sequence")).toMap();
    if (m_report.value(QStringLiteral("playbackCompleted")).toBool()
        && m_report.value(QStringLiteral("versionId")).toString() == identity.value(QStringLiteral("versionId")).toString()
        && m_report.value(QStringLiteral("revisionId")).toString() == identity.value(QStringLiteral("revisionId")).toString()) {
        if (!applyFindingReviewStatuses()) {
            m_message = QStringLiteral("提示状态已保存，但复核清单读取失败：%1").arg(m_report.value(QStringLiteral("reviewError")).toString());
            emit changed(); return false;
        }
    }
    m_message = QStringLiteral("已更新此剪辑版本与修订的检查提示状态。");
    emit changed();
    return true;
}
bool SequencePreviewController::startWithConsent(const QVariantMap& baseline, double first, double last, int dimension, bool reuseCache, const QString& consent,
    bool useVideoProxies, const QString& multicamGroupId, bool bypassAudioEffects)
{
    if (busy()) return false;
    reset(); project::ProjectInfo info; project::ProjectDraft draft; SequencePreviewPlan prepared; QString error;
    const auto fail = [&](const QString& message) { m_status = "failed"; m_message = message; emit changed(); return false; };
    if (!preparePlan(m_projects, baseline, first, last, dimension, &info, &draft, &prepared, &error, multicamGroupId)) return fail(error);
    if (!m_projects->beginAudioIo()) return fail(m_projects->errorMessage());
    emit m_projects->audioPlaybackRequested(this);
    m_baseline = baseline; m_invalidated = false; m_timedOut = false;
    m_cancelled = std::make_shared<std::atomic_bool>(false); m_paused = std::make_shared<std::atomic_bool>(false);
    m_navigation = std::make_shared<SequencePreviewNavigation>(); m_navigation->loop.store(m_loop);
    m_firstFrame = prepared.firstFrame; m_endFrame = prepared.endFrame;
    m_maximumDimension = dimension; m_reuseCache = reuseCache; m_useVideoProxies = useVideoProxies;
    m_bypassAudioEffects = bypassAudioEffects;
    m_multicamGroupId = multicamGroupId;
    m_result = std::make_shared<SequencePreviewResult>();
    const auto version = baseline.value("sequence").toMap().value("versionId").toString();
    if (!multicamGroupId.isEmpty()) m_subtitles = {{"ready", true}};
    else for (const auto& sequence : draft.editSequences) if (sequence.versionId == version)
        m_subtitles = project::sequenceSubtitleSelection(draft, sequence, prepared.firstSample, prepared.endSample);
    if (!m_subtitles.value("ready").toBool()) { m_projects->endAudioIo(); return fail(m_subtitles.value("error").toString()); }
    m_thread = QThread::create([this, info, draft, prepared, version, consent, useVideoProxies, bypassAudioEffects, workers = m_workers,
        cacheRoot = reuseCache ? defaultSequencePictureCacheRoot() : QString{},
        cancelled = m_cancelled, paused = m_paused, result = m_result, frames = m_frames, navigation = m_navigation] {
        try { *result = playSequencePreview(info, draft, version, prepared, workers, *cancelled, *paused, frames.get(),
            [this](const QString& phase) { emit phaseRequested(phase); }, cacheRoot, navigation.get(), consent, useVideoProxies, bypassAudioEffects); }
        catch (...) { result->error = QStringLiteral("序列预览异常结束，原件和剪辑仍保留。"); frames->clear(); }
    });
    connect(m_thread, &QThread::finished, this, &SequencePreviewController::finish);
    m_status = "preparing"; m_message = QStringLiteral("正在准备当前剪辑版本的预览副本…");
    m_timeout.start(); m_refresh.start(); m_thread->start(); emit changed(); return true;
}
bool SequencePreviewController::clearCache()
{
    if (busy() || m_projects->audioIoBusy()) return false;
    QString error;
    const bool ok = clearSequencePictureCache(defaultSequencePictureCacheRoot(), &error);
    m_message = ok ? QStringLiteral("已清理可识别的本机画面预览缓存；原件和剪辑仍保留。") : error;
    emit changed(); return ok;
}
void SequencePreviewController::pause(bool paused)
{
    if (!busy() || m_cancelled->load() || (m_status != "playing" && m_status != "paused")) return;
    m_paused->store(paused); m_status = paused ? "paused" : "playing";
    m_message = paused ? QStringLiteral("预览已暂停，可继续或停止。") : QStringLiteral("正在继续共同预览。"); emit changed();
}
bool SequencePreviewController::seekFrame(double frame)
{
    if (!busy() || m_invalidated || m_cancelled->load() || (m_status != "playing" && m_status != "paused")) return false;
    if (!std::isfinite(frame) || std::floor(frame) != frame || frame < m_firstFrame || frame >= m_endFrame) {
        m_message = QStringLiteral("定位须在本次已准备的区间 [%1, %2) 内。结束帧不包含。").arg(m_firstFrame).arg(m_endFrame);
        emit changed(); return false;
    }
    m_navigation->requestedFrame.store(qint64(frame));
    m_requestedFrame = qint64(frame);
    m_message = QStringLiteral("正在定位到第 %1 帧…").arg(qint64(frame)); emit changed(); return true;
}
bool SequencePreviewController::stepFrame(int direction)
{
    if ((direction != -1 && direction != 1) || !busy() || !m_navigation || m_frame.videoFrame < 0
        || (m_status != "playing" && m_status != "paused")) return false;
    // 连续按键以界面最后请求为基准，工作线程领取请求后也不会重复同一帧。
    const auto target = (m_requestedFrame >= 0 ? m_requestedFrame : m_frame.videoFrame) + direction;
    if (target < m_firstFrame || target >= m_endFrame) return seekFrame(double(target));
    pause(true); return seekFrame(double(target));
}
void SequencePreviewController::setLoop(bool enabled)
{
    m_loop = enabled;
    if (m_navigation) m_navigation->loop.store(enabled);
}
void SequencePreviewController::cancel()
{
    if (!busy()) return;
    m_cancelled->store(true); m_timeout.stop(); m_message = QStringLiteral("正在停止序列预览，等待当前读取与设备清理…"); emit changed();
}
void SequencePreviewController::clearFrame()
{ m_requestedFrame = -1; m_frames->clear(); m_frame = m_frames->state(); emit frameChanged(); }
QVariantList SequencePreviewController::activeSubtitles() const
{
    return m_frame.image.isNull() ? QVariantList{} : project::activeSequenceSubtitles(m_subtitles, m_frame.positionTicks);
}
void SequencePreviewController::reset()
{
    cancel(); m_invalidated = true; m_baseline.clear(); m_report.clear(); m_subtitles.clear(); clearFrame();
    m_multicamGroupId.clear(); m_bypassAudioEffects = false;
    m_status = "idle"; m_message.clear(); emit changed();
}
void SequencePreviewController::contextChanged()
{
    if (m_baseline.isEmpty() || m_invalidated) return;
    project::ProjectInfo info; project::ProjectDraft draft;
    if (m_projects->captureEditSequence(m_baseline, &info, &draft, nullptr)) return;
    reset(); m_status = "stale"; m_message = QStringLiteral("作品或剪辑已变化，旧预览已清除，请重新打开。"); emit changed();
}
void SequencePreviewController::finish()
{
    m_timeout.stop(); m_refresh.stop(); contextChanged();
    m_thread->deleteLater(); m_thread = nullptr; m_projects->endAudioIo();
    if (m_result->cleanupFailed) { clearFrame(); m_status = "failed"; m_message = m_result->error; }
    else if (m_invalidated) clearFrame();
    else if (m_cancelled->load()) {
        clearFrame(); m_status = m_timedOut ? "failed" : "cancelled";
        m_message = m_timedOut ? QStringLiteral("预览准备或复核超时，未记为完成。") : QStringLiteral("预览已停止，未记为完整播放。");
    } else if (!m_result->success) {
        clearFrame(); m_report = m_result->report;
        m_status = m_result->supportConfirmationNeeded ? "confirmation_required" : "failed"; m_message = m_result->error;
    }
    else {
        m_frame = m_frames->state(); m_report = m_result->report; m_status = "completed";
        m_report.insert("subtitles", m_subtitles);
        applyFindingReviewStatuses();
        if (m_report.value(QStringLiteral("playbackCompleted")).toBool() && m_multicamGroupId.isEmpty()) {
            QVariantList findings;
            const auto appendFindings = [&findings](const QVariantMap& section) {
                for (const auto& value : section.value(QStringLiteral("findings")).toList()) findings.append(value);
            };
            appendFindings(m_report.value(QStringLiteral("audioSignalAnalysis")).toMap());
            appendFindings(m_report.value(QStringLiteral("videoFrameAnalysis")).toMap());
            const auto audio = m_report.value(QStringLiteral("audioSignalAnalysis")).toMap();
            const auto video = m_report.value(QStringLiteral("videoFrameAnalysis")).toMap();
            QStringList audioMethods;
            for (const auto* key : {"loudnessMethod", "truePeakMethod", "dialogueBalanceMethod", "coordinateBasis"}) {
                const auto method = audio.value(QLatin1String(key)).toString();
                if (!method.isEmpty()) audioMethods.append(method);
            }
            const QVariantMap analysis{
                {QStringLiteral("audioMethod"), audioMethods.join(QLatin1Char('\n'))},
                {QStringLiteral("videoMethod"), video.value(QStringLiteral("method"))},
                {QStringLiteral("contextMethod"), video.value(QStringLiteral("contextMethod"))},
                {QStringLiteral("playbackCompleted"), true},
                {QStringLiteral("checkedAt"), QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)}};
            const auto workspace = m_projects->recordSequenceReviewRun(m_baseline, m_firstFrame, m_endFrame, findings, analysis);
            if (workspace.value(QStringLiteral("ready")).toBool()) {
                m_report.insert(QStringLiteral("versionFindings"), workspace);
            } else {
                m_report.insert(QStringLiteral("versionFindingsError"), workspace.value(QStringLiteral("error")));
            }
        }
        m_message = m_report.value("playbackCompleted").toBool()
            ? QStringLiteral("所选区间完整播放及原件复核已完成；听感与实际设备延迟仍需人工判断。")
            : QStringLiteral("定位后的播放及原件复核已完成；本次未从头连续播放整个选区。");
    }
    emit frameChanged(); emit changed();
}
} // 命名空间 sceneforge::media
