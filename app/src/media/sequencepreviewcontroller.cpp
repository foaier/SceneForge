#include "sequencepreviewcontroller.h"
#include "sequencepicturecache.h"
#include "../project/projectcontroller.h"
#include "../project/sequencesubtitles.h"
#include "../project/sequenceinputs.h"
#include <QCoreApplication>
#include <QDir>
#include <cmath>

namespace sceneforge::media {
namespace {
bool preparePlan(project::ProjectController* projects, const QVariantMap& baseline, double first, double last, int dimension,
    project::ProjectInfo* info, project::ProjectDraft* draft, SequencePreviewPlan* plan, QString* error)
{
    if (!std::isfinite(first) || !std::isfinite(last) || std::floor(first) != first || std::floor(last) != last
        || first < 0 || first > 86400LL * 240 || last < -1 || last > 86400LL * 240) {
        *error = QStringLiteral("请输入非负整数帧区间；结束留空表示实际剪辑末尾。"); return false;
    }
    if (!projects->captureEditSequence(baseline, info, draft, error)) return false;
    const auto version = baseline.value("sequence").toMap().value("versionId").toString();
    for (const auto& sequence : draft->editSequences) if (sequence.versionId == version)
        return makeSequencePreviewPlan(sequence, qint64(first), qint64(last), dimension, plan, error);
    *error = QStringLiteral("请选择已有剪辑版本。"); return false;
}
}
SequencePreviewController::SequencePreviewController(project::ProjectController* projects, QObject* parent, SequencePreviewWorkers workers)
    : QObject(parent), m_projects(projects), m_workers(std::move(workers))
{
    const QDir root(QCoreApplication::applicationDirPath());
    if (m_workers.probe.isEmpty()) m_workers.probe = root.filePath("media-probe/SceneForgeMediaProbeWorker.exe");
    if (m_workers.mix.isEmpty()) m_workers.mix = root.filePath("sequence-engine/SceneForgeSequenceWorker.exe");
    if (m_workers.picture.isEmpty()) m_workers.picture = root.filePath("sequence-video/SceneForgePictureWorker.exe");
    m_refresh.setInterval(16); m_timeout.setSingleShot(true); m_timeout.setInterval(300000);
    connect(&m_refresh, &QTimer::timeout, this, [this] {
        if (!busy() || m_invalidated || m_cancelled->load()) return;
        const auto frame = m_frames->state();
        if (frame.revision != m_frame.revision) { m_frame = frame; emit frameChanged(); }
    });
    connect(&m_timeout, &QTimer::timeout, this, [this] { m_timedOut = true; cancel(); });
    connect(this, &SequencePreviewController::phaseRequested, this, [this](const QString& phase) {
        if (!busy() || m_invalidated || m_cancelled->load()) return;
        m_status = phase;
        if (phase == "playing") {
            m_timeout.stop(); m_message = QStringLiteral("正在共同预览画面轨和声音轨，可暂停或停止后调整范围。");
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
QVariantMap SequencePreviewController::plan(const QVariantMap& baseline, double first, double last, int dimension) const
{
    project::ProjectInfo info; project::ProjectDraft draft; SequencePreviewPlan prepared; QString error;
    if (!preparePlan(m_projects, baseline, first, last, dimension, &info, &draft, &prepared, &error)) return {{"ready", false}, {"error", error}};
    const auto rate = baseline.value("sequence").toMap().value("frameRate").toMap();
    auto result = sequencePreviewPlanView(prepared, {rate.value("numerator").toInt(), rate.value("denominator").toInt()});
    project::SequenceInputPlan inputs;
    if (!project::collectSequenceInputs(draft, baseline.value("sequence").toMap().value("versionId").toString(), &inputs, &error))
        return {{"ready", false}, {"error", error}};
    QVariantList issues;
    for (const auto& issue : inputs.issues) issues.append(QVariantMap{{"clipId", issue.clipId}, {"code", issue.code}, {"message", issue.message}});
    result.insert("sourceIssues", issues); result.insert("duckedClips", inputs.duckedClipIds.size());
    for (const auto& sequence : draft.editSequences) if (sequence.versionId == baseline.value("sequence").toMap().value("versionId").toString())
        result.insert("subtitles", project::sequenceSubtitleSelection(draft, sequence, prepared.firstSample, prepared.endSample));
    if (!result.value("subtitles").toMap().value("ready").toBool())
        return {{"ready", false}, {"error", result.value("subtitles").toMap().value("error")}};
    return result;
}
bool SequencePreviewController::start(const QVariantMap& baseline, double first, double last, int dimension, bool reuseCache)
{
    if (busy()) return false;
    reset(); project::ProjectInfo info; project::ProjectDraft draft; SequencePreviewPlan prepared; QString error;
    const auto fail = [&](const QString& message) { m_status = "failed"; m_message = message; emit changed(); return false; };
    if (!preparePlan(m_projects, baseline, first, last, dimension, &info, &draft, &prepared, &error)) return fail(error);
    if (!m_projects->beginAudioIo()) return fail(m_projects->errorMessage());
    emit m_projects->audioPlaybackRequested(this);
    m_baseline = baseline; m_invalidated = false; m_timedOut = false;
    m_cancelled = std::make_shared<std::atomic_bool>(false); m_paused = std::make_shared<std::atomic_bool>(false);
    m_result = std::make_shared<SequencePreviewResult>();
    const auto version = baseline.value("sequence").toMap().value("versionId").toString();
    for (const auto& sequence : draft.editSequences) if (sequence.versionId == version)
        m_subtitles = project::sequenceSubtitleSelection(draft, sequence, prepared.firstSample, prepared.endSample);
    if (!m_subtitles.value("ready").toBool()) { m_projects->endAudioIo(); return fail(m_subtitles.value("error").toString()); }
    m_thread = QThread::create([this, info, draft, prepared, version, workers = m_workers,
        cacheRoot = reuseCache ? defaultSequencePictureCacheRoot() : QString{},
        cancelled = m_cancelled, paused = m_paused, result = m_result, frames = m_frames] {
        try { *result = playSequencePreview(info, draft, version, prepared, workers, *cancelled, *paused, frames.get(),
            [this](const QString& phase) { emit phaseRequested(phase); }, cacheRoot); }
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
void SequencePreviewController::cancel()
{
    if (!busy()) return;
    m_cancelled->store(true); m_timeout.stop(); m_message = QStringLiteral("正在停止序列预览，等待当前读取与设备清理…"); emit changed();
}
void SequencePreviewController::clearFrame()
{ m_frames->clear(); m_frame = m_frames->state(); emit frameChanged(); }
QVariantList SequencePreviewController::activeSubtitles() const
{
    return m_frame.image.isNull() ? QVariantList{} : project::activeSequenceSubtitles(m_subtitles, m_frame.positionTicks);
}
void SequencePreviewController::reset()
{
    cancel(); m_invalidated = true; m_baseline.clear(); m_report.clear(); m_subtitles.clear(); clearFrame();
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
    } else if (!m_result->success) { clearFrame(); m_status = "failed"; m_message = m_result->error; }
    else {
        m_frame = m_frames->state(); m_report = m_result->report; m_status = "completed";
        m_report.insert("subtitles", m_subtitles);
        m_message = QStringLiteral("所选区间播放及原件复核已完成。画面抽样显示统计可查看；听感与实际设备延迟仍需人工判断。");
    }
    emit frameChanged(); emit changed();
}
} // 命名空间 sceneforge::media
