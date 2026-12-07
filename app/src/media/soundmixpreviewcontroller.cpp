#include "soundmixpreviewcontroller.h"
#include "soundmixjob.h"
#include "soundmixsubtitles.h"
#include "../project/projectcontroller.h"
#include <QJsonObject>
#include <cmath>

namespace sceneforge::media {
namespace {
bool same(const QVariantMap& left, const QVariantMap& right)
{ return !left.isEmpty() && QJsonObject::fromVariantMap(left) == QJsonObject::fromVariantMap(right); }
QString previewRange(const QVariantMap& plan, double firstSeconds, double endSeconds, qint64* firstFrame, qint64* endFrame)
{
    if (!std::isfinite(firstSeconds) || !std::isfinite(endSeconds) || firstSeconds < 0 || firstSeconds > 172800
        || (endSeconds != -1 && (endSeconds <= firstSeconds || endSeconds > 172800)))
        return QStringLiteral("请输入有效的预览起止秒数。");
    *firstFrame = qRound64(firstSeconds * pcmMixSampleRate);
    *endFrame = endSeconds == -1 ? plan.value("durationFrames").toLongLong() : qRound64(endSeconds * pcmMixSampleRate);
    if (*endFrame <= *firstFrame || *endFrame > plan.value("durationFrames").toLongLong() || *endFrame - *firstFrame > maximumMixOutputBytes / 4)
        return QStringLiteral("预览区间须在声音范围内，单次混音最多 2 GiB，请缩小区间。");
    return {};
}
}
SoundMixPreviewController::SoundMixPreviewController(project::ProjectController* projects, QObject* parent)
    : QObject(parent), m_projects(projects)
{
    m_timeout.setSingleShot(true); m_timeout.setInterval(60000); m_refresh.setInterval(16);
    connect(&m_timeout, &QTimer::timeout, this, [this] { m_timedOut = true; cancel(); });
    connect(&m_refresh, &QTimer::timeout, this, [this] {
        if (m_invalidated || !busy() || m_cancelled->load()) return;
        const auto frame = m_frames->state();
        if (frame.revision != m_frame.revision) { m_frame = frame; emit frameChanged(); }
    });
    connect(this, &SoundMixPreviewController::phaseRequested, this, [this](const QString& phase) {
        if (!busy() || m_invalidated || m_cancelled->load()) return;
        m_status = phase;
        if (phase == "playing") { m_timeout.stop(); m_message = QStringLiteral("正在播放已确认区间的混音和实际画面，视频原声不混入。可停止后调整声音再重播。"); }
        else {
            m_timeout.start();
            m_message = phase == "verifying" ? QStringLiteral("播放已结束，正在复核所有声音和视频原件…") : QStringLiteral("正在核验原件、混音和准备画面，可取消…");
        }
        emit frameChanged(); emit changed();
    }, Qt::QueuedConnection);
    connect(projects, &project::ProjectController::projectChanged, this, &SoundMixPreviewController::contextChanged);
    connect(projects, &project::ProjectController::episodeChanged, this, &SoundMixPreviewController::contextChanged);
    connect(projects, &project::ProjectController::draftChanged, this, &SoundMixPreviewController::contextChanged);
}
SoundMixPreviewController::~SoundMixPreviewController()
{
    if (m_thread) { m_cancelled->store(true); m_thread->wait(); delete m_thread; m_projects->endAudioIo(); }
}
QVariantMap SoundMixPreviewController::context(const QVariantMap& plan) const
{
    const auto current = m_projects->soundMixSnapshot(plan.value("language").toString(), plan.value("sceneId").toString(), plan.value("shotId").toString());
    if (!same(plan, current) || !current.value("ready").toBool() || plan.value("shotId").toString().isEmpty()) return {};
    QVariantMap shot;
    for (const auto& value : m_projects->shots()) if (value.toMap().value("id") == plan.value("shotId")) shot = value.toMap();
    if (shot.isEmpty()) return {};
    QSet<QString> linked;
    for (const auto& value : shot.value("mediaAssets").toList()) linked.insert(value.toMap().value("assetId").toString());
    QVariantList videos;
    for (const auto& value : m_projects->mediaAssets()) {
        const auto asset = value.toMap();
        if (asset.value("mediaType") == "video" && linked.contains(asset.value("id").toString())) videos.append(asset);
    }
    QVariantList subtitles;
    for (const auto& value : m_projects->subtitleTracks()) {
        const auto track = value.toMap();
        if (track.value("shotId") == plan.value("shotId")
            && track.value("language").toString().compare(plan.value("language").toString(), Qt::CaseInsensitive) == 0) subtitles.append(track);
    }
    return {{"projectId", m_projects->currentProjectId()}, {"root", m_projects->currentProjectPath()},
        {"episodeId", m_projects->currentEpisodeId()}, {"plan", current}, {"shotTitle", shot.value("title")},
        {"videos", videos}, {"subtitleTracks", subtitles}};
}
QVariantMap SoundMixPreviewController::subtitleSelection(const QVariantMap& baseline, const QString& trackId,
                                                       double firstSeconds, double endSeconds) const
{
    const auto plan = baseline.value("plan").toMap();
    if (!same(baseline, context(plan))) return {{"ready", false}, {"error", QStringLiteral("声音、镜头或字幕已变化，请重新检查范围。")}};
    qint64 firstFrame = 0, endFrame = 0;
    const auto error = previewRange(plan, firstSeconds, endSeconds, &firstFrame, &endFrame);
    if (!error.isEmpty()) return {{"ready", false}, {"error", error}};
    return soundMixSubtitleSelection(baseline, trackId, firstFrame, endFrame);
}
QVariantList SoundMixPreviewController::activeSubtitles() const
{
    if (m_status != "playing" || m_invalidated || !busy() || m_cancelled->load()) return {};
    return activeSoundMixSubtitles(m_subtitles, m_frame.positionTicks);
}
bool SoundMixPreviewController::start(const QVariantMap& baseline, const QString& videoId, bool originConfirmed,
    double firstSeconds, double endSeconds, const QString& trackId)
{
    if (busy()) return false;
    reset();
    const auto plan = baseline.value("plan").toMap();
    const auto fail = [&](const QString& error) { m_status = "failed"; m_message = error; emit changed(); return false; };
    if (!same(baseline, context(plan))) return fail(QStringLiteral("混音范围、镜头关联或字幕已变化，请重新检查单镜头范围。"));
    project::MediaAssetDraft video;
    for (const auto& value : baseline.value("videos").toList()) {
        const auto asset = value.toMap();
        if (asset.value("id") != videoId) continue;
        video.id = videoId; video.mediaType = "video"; video.relativePath = asset.value("relativePath").toString();
        video.sha256 = asset.value("sha256").toString(); video.fileSize = asset.value("fileSize").toLongLong();
        video.format = asset.value("format").toString(); video.sourceName = asset.value("sourceName").toString();
        video.sourceType = asset.value("sourceType").toString(); video.rightsStatus = asset.value("rightsStatus").toString();
        video.createdAt = asset.value("createdAt").toString();
    }
    if (video.id.isEmpty() || !originConfirmed) return fail(QStringLiteral("请选择该镜头的实际视频，并确认视频首帧与镜头声音零秒对应。"));
    qint64 firstFrame = 0, endFrame = 0;
    const auto error = previewRange(plan, firstSeconds, endSeconds, &firstFrame, &endFrame);
    if (!error.isEmpty()) return fail(error);
    const auto subtitles = soundMixSubtitleSelection(baseline, trackId, firstFrame, endFrame);
    if (!subtitles.value("ready").toBool()) return fail(subtitles.value("error").toString());
    if (!m_projects->beginAudioIo()) return fail(m_projects->errorMessage());
    emit m_projects->audioPlaybackRequested(this);
    m_baseline = baseline; m_subtitles = subtitles; m_invalidated = false; m_timedOut = false;
    m_cancelled = std::make_shared<std::atomic_bool>(false); m_result = std::make_shared<SoundMixPreviewResult>();
    m_thread = QThread::create([this, root = baseline.value("root").toString(), plan, video, firstFrame, endFrame,
                                cancelled = m_cancelled, result = m_result, frames = m_frames] {
        try { *result = playSoundMixPreview(root, plan, video, firstFrame, endFrame, *cancelled, frames.get(), [this](const QString& phase) { emit phaseRequested(phase); }); }
        catch (...) { result->success = false; result->error = QStringLiteral("混音画面预览异常中止，原件保持不变。"); frames->clear(); }
    });
    connect(m_thread, &QThread::finished, this, &SoundMixPreviewController::finish);
    m_status = "preparing"; m_message = QStringLiteral("正在准备混音和画面，60 秒无准备进度将请求取消，需等待系统读取返回。");
    m_timeout.start(); m_refresh.start(); m_thread->start(); emit changed(); return true;
}
void SoundMixPreviewController::finish()
{
    m_timeout.stop(); m_refresh.stop(); contextChanged();
    m_thread->deleteLater(); m_thread = nullptr; m_projects->endAudioIo();
    if (m_result->cleanupFailed) { clearFrame(); m_status = "failed"; m_message = m_result->error; }
    else if (m_invalidated) clearFrame();
    else if (m_cancelled->load()) {
        clearFrame(); m_status = m_timedOut ? "failed" : "cancelled";
        m_message = m_timedOut ? QStringLiteral("准备或原件复核超时，未记为完整播放。") : QStringLiteral("混音画面预览已停止，未记为完整播放。");
    } else if (!m_result->success) { clearFrame(); m_status = "failed"; m_message = m_result->error; }
    else {
        m_frame = m_frames->state(); m_report = m_result->report; m_status = "completed";
        m_report.insert("subtitles", m_subtitles);
        m_message = QStringLiteral("混音和画面已播放至结束，所有原件复核通过。听感、口型和实际设备延迟仍需人工判断。");
    }
    emit frameChanged(); emit changed();
}
void SoundMixPreviewController::contextChanged()
{
    if (m_baseline.isEmpty() || m_invalidated || same(m_baseline, context(m_baseline.value("plan").toMap()))) return;
    reset(); m_status = "stale"; m_message = QStringLiteral("声音、作品、镜头关联或字幕已变化，旧预览已清除，请重新确认范围。"); emit changed();
}
void SoundMixPreviewController::clearFrame()
{ m_frames->clear(); m_frame = m_frames->state(); emit frameChanged(); }
void SoundMixPreviewController::cancel()
{
    if (!busy()) return;
    m_cancelled->store(true); m_timeout.stop(); m_message = QStringLiteral("正在停止混音画面预览，等待当前设备／读取返回…"); emit frameChanged(); emit changed();
}
void SoundMixPreviewController::reset()
{
    cancel(); m_invalidated = true; m_baseline.clear(); m_report.clear(); m_subtitles.clear(); m_status = "idle"; m_message.clear(); clearFrame(); emit changed();
}
}
