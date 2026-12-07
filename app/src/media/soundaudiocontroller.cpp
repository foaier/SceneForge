#include "soundaudiocontroller.h"
#include "wavestreamjob.h"
#include "../project/projectcontroller.h"
#include <QJsonObject>
#include <cmath>

namespace sceneforge::media {
namespace {
bool same(const QVariantMap& left, const QVariantMap& right)
{ return !left.isEmpty() && QJsonObject::fromVariantMap(left) == QJsonObject::fromVariantMap(right); }

}
SoundAudioController::SoundAudioController(project::ProjectController* projects, QObject* parent)
    : QObject(parent), m_projects(projects), m_output(this)
{
    m_timeout.setSingleShot(true); m_timeout.setInterval(60000);
    connect(&m_timeout, &QTimer::timeout, this, [this] { m_timedOut = true; if (m_cancelled) m_cancelled->store(true); });
    connect(&m_output, &platform::PcmAudioOutput::finished, this, [this] { setState("completed", QStringLiteral("试听已结束。") + m_audio->warning + m_output.warning()); });
    connect(&m_output, &platform::PcmAudioOutput::failed, this, [this](const QString& error) { setState("failed", error); });
    connect(projects, &project::ProjectController::audioPlaybackRequested, this, [this](QObject* owner) { if (owner != this && busy()) cancel(); });
    const auto changed = [this] {
        if (busy() && !same(m_baseline, currentSnapshot())) cancel();
        if (!m_report.isEmpty()) { m_report.clear(); emit this->changed(); }
    };
    connect(projects, &project::ProjectController::projectChanged, this, changed);
    connect(projects, &project::ProjectController::episodeChanged, this, changed);
    connect(projects, &project::ProjectController::draftChanged, this, changed);
}
SoundAudioController::~SoundAudioController()
{
    cancel();
    if (m_thread) {
        m_thread->wait(); discard(); delete m_thread; m_projects->endAudioIo();
    }
}
bool SoundAudioController::busy() const { return m_thread || m_status == "playing" || m_output.playing(); }
QString SoundAudioController::status() const { return m_status; }
QString SoundAudioController::message() const { return m_message; }
QVariantMap SoundAudioController::mixReport() const { return m_report; }
void SoundAudioController::setState(const QString& status, const QString& message) { m_status = status; m_message = message; emit changed(); }
QVariantMap SoundAudioController::currentSnapshot() const
{
    return m_mode == "mix" ? m_projects->soundMixSnapshot(m_baseline.value("language").toString(),
        m_baseline.value("sceneId").toString(), m_baseline.value("shotId").toString()) : m_projects->soundCueSnapshot(m_cueId);
}
bool SoundAudioController::begin(const QVariantMap& baseline, const QString& cueId, const QString& mode)
{
    if (busy()) return false;
    if (!m_projects->beginAudioIo()) { setState("failed", m_projects->errorMessage()); return false; }
    emit m_projects->audioPlaybackRequested(this);
    m_baseline = baseline; m_cueId = cueId; m_mode = mode; m_root = m_projects->currentProjectPath();
    m_timedOut = false; m_report.clear();
    m_cancelled = std::make_shared<std::atomic_bool>(false);
    m_audio = std::make_shared<DialogueAudioJobResult>(); m_mix = std::make_shared<SoundMixPlaybackResult>();
    return true;
}
void SoundAudioController::launch(const QString& message)
{
    connect(m_thread, &QThread::finished, this, &SoundAudioController::finishJob);
    setState(m_mode == "import" ? "importing" : "reading", message);
    m_timeout.start(); m_thread->start();
}
bool SoundAudioController::importRecording(const QString& cueId, const QUrl& source, const QString& title,
    const QString& description, const QString& rightsStatus, const QString& rightsEvidence)
{
    if (busy()) return false;
    const auto baseline = m_projects->soundCueSnapshot(cueId);
    if (cueId.isEmpty() || baseline.isEmpty() || !source.isLocalFile() || title.trimmed().isEmpty() || title.size() > 200
        || description.trimmed().isEmpty() || description.size() > 4000 || rightsEvidence.size() > 4000
        || !QStringList{"unknown", "pending", "authorized", "restricted", "unusable"}.contains(rightsStatus)
        || (rightsStatus == "authorized" && rightsEvidence.trimmed().isEmpty()) || baseline.value("candidates").toList().size() >= 50) {
        setState("failed", QStringLiteral("请先保存声音条目，选择本机音频并填写名称、来源及授权；每项最多 50 个候选。")); return false;
    }
    if (!begin(baseline, cueId, "import")) return false;
    m_fields = {{"title", title}, {"source", description}, {"rights", rightsStatus}, {"evidence", rightsEvidence}};
    m_thread = QThread::create([root = m_root, path = source.toLocalFile(), cancelled = m_cancelled, result = m_audio] {
        *result = importSoundRecording(root, path, *cancelled);
    });
    launch(QStringLiteral("正在复制并校验声音原件…")); return true;
}
bool SoundAudioController::preview(const QString& cueId, const QString& candidateId, bool whole)
{
    if (busy()) return false;
    const auto baseline = m_projects->soundCueSnapshot(cueId);
    QVariantMap value;
    for (const auto& item : baseline.value("candidates").toList()) if (item.toMap().value("id") == candidateId) value = item.toMap();
    auto raw = value;
    for (const auto& key : {"asset", "fileMissing", "stale", "clipStartSeconds", "clipEndSeconds", "directionSnapshot"}) raw.remove(key);
    project::AudioClipDraft clip; QString error;
    if (cueId.isEmpty() || !project::decodeAudioClip(raw, &clip, &error)) { setState("failed", error.isEmpty() ? QStringLiteral("声音候选不存在。") : error); return false; }
    if (!begin(baseline, cueId, "preview")) return false;
    if (whole) { clip.firstFrame = 0; clip.endFrame = clip.format.frameCount; }
    m_thread = QThread::create([this, root = m_root, asset = value.value("asset").toMap(), clip, cancelled = m_cancelled, result = m_audio] {
        if ((clip.endFrame - clip.firstFrame) * clip.format.frameBytes <= 32LL * 1024 * 1024) {
            *result = readRecordingFrames(root, asset, clip.format, clip.firstFrame, clip.endFrame, *cancelled);
            return;
        }
        const auto streamed = playWaveStream(root, asset, clip.format, clip.firstFrame, clip.endFrame, *cancelled,
            [this, cancelled](bool playing) {
                QMetaObject::invokeMethod(this, [this, cancelled, playing] {
                    if (m_cancelled != cancelled || cancelled->load() || !m_thread) return;
                    if (playing) { m_timeout.stop(); setState("playing", QStringLiteral("正在流式试听长音频，可随时停止。")); }
                    else { m_timeout.start(); setState("reading", QStringLiteral("播放结束，正在复核声音原件…")); }
                }, Qt::QueuedConnection);
            });
        result->success = streamed.success; result->error = streamed.error;
        result->warning = streamed.warning;
        result->streamed = true; result->playbackCleanupFailed = streamed.cleanupFailed;
    });
    launch(QStringLiteral("正在校验并读取声音片段…")); return true;
}
bool SoundAudioController::previewMix(const QVariantMap& baseline, double firstSeconds, double endSeconds)
{
    if (busy()) return false;
    m_report.clear();
    const auto current = m_projects->soundMixSnapshot(baseline.value("language").toString(), baseline.value("sceneId").toString(), baseline.value("shotId").toString());
    if (!same(current, baseline) || !current.value("ready").toBool()) {
        setState("failed", QStringLiteral("试听范围尚未就绪或内容已变化，请重新检查并确认。")); return false;
    }
    const auto totalFrames = current.value("durationFrames").toLongLong();
    if (!std::isfinite(firstSeconds) || !std::isfinite(endSeconds) || firstSeconds < 0 || firstSeconds > 172800
        || (endSeconds != -1 && (endSeconds <= firstSeconds || endSeconds > 172800))) {
        setState("failed", QStringLiteral("请输入有效的试听起止秒数，终点必须晚于起点。")); return false;
    }
    const auto firstFrame = qRound64(firstSeconds * pcmMixSampleRate);
    const auto endFrame = endSeconds == -1 ? totalFrames : qRound64(endSeconds * pcmMixSampleRate);
    if (firstFrame < 0 || endFrame <= firstFrame || endFrame > totalFrames || endFrame - firstFrame > maximumMixOutputBytes / 4) {
        setState("failed", QStringLiteral("试听区间须在当前声音范围内，单次输出最多 2 GiB；请缩小区间。")); return false;
    }
    if (!begin(current, {}, "mix")) return false;
    m_mixFirstFrame = firstFrame;
    m_thread = QThread::create([this, root = m_root, plan = current, firstFrame, endFrame, cancelled = m_cancelled, result = m_mix] {
        SoundMixCallbacks callbacks;
        callbacks.progress = [this, cancelled] {
            QMetaObject::invokeMethod(this, [this, cancelled] {
                if (m_cancelled == cancelled && !cancelled->load() && m_thread && m_status != "playing") m_timeout.start();
            }, Qt::QueuedConnection);
        };
        callbacks.rendered = [this, cancelled, firstFrame](const PcmMixResult& analysis) {
            const auto value = soundMixReport(analysis, firstFrame);
            QMetaObject::invokeMethod(this, [this, cancelled, value] {
                if (m_cancelled != cancelled || cancelled->load() || !m_thread) return;
                m_report = value; emit changed();
            }, Qt::QueuedConnection);
        };
        callbacks.playbackChanged = [this, cancelled](bool playing) {
            QMetaObject::invokeMethod(this, [this, cancelled, playing] {
                if (m_cancelled != cancelled || cancelled->load() || !m_thread) return;
                if (playing) { m_timeout.stop(); setState("playing", QStringLiteral("正在流式播放选定区间的混音，可停止试听。")); }
                else { m_timeout.start(); setState("reading", QStringLiteral("播放结束，正在复核混音来源…")); }
            }, Qt::QueuedConnection);
        };
        *result = playSoundMix(root, plan, firstFrame, endFrame, *cancelled, callbacks);
    });
    launch(QStringLiteral("正在校验声音原件并生成本机混合试听…")); return true;
}
void SoundAudioController::discard()
{
    if (m_mode == "import" && !m_audio->asset.id.isEmpty() && !removeUnregisteredRecording(m_root, m_audio->asset))
        m_message += QStringLiteral(" 未登记的副本未能清理，请检查作品声音目录。");
}
void SoundAudioController::finishJob()
{
    m_timeout.stop(); m_thread->deleteLater(); m_thread = nullptr; m_projects->endAudioIo();
    const auto fail = [&](const QString& state, const QString& message) { m_status = state; m_message = message; discard(); emit changed(); };
    if (m_audio->playbackCleanupFailed || m_mix->cleanupFailed) { m_report.clear(); fail("failed", m_mode == "mix" ? m_mix->error : m_audio->error); return; }
    if (m_cancelled->load()) {
        if (m_timedOut) m_report.clear();
        fail(m_timedOut ? "failed" : "cancelled", m_timedOut ? QStringLiteral("声音操作超时，结果未采用。") : QStringLiteral("声音操作已取消。")); return;
    }
    if (!(m_mode == "mix" ? m_mix->success : m_audio->success)) { m_report.clear(); fail("failed", m_mode == "mix" ? m_mix->error : m_audio->error); return; }
    if (!same(m_baseline, currentSnapshot())) { m_report.clear(); fail("failed", QStringLiteral("作品或声音内容已变化，已丢弃旧结果。")); return; }
    if (m_mode == "mix") {
        m_report = soundMixReport(m_mix->analysis, m_mixFirstFrame); m_report.insert("playbackCompleted", true);
        setState("completed", QStringLiteral("选定区间已播放完成，混音原件复核通过。")); return;
    }
    if (m_audio->streamed) { setState("completed", QStringLiteral("长音频试听已结束，原件复核通过。") + m_audio->warning); return; }
    if (m_mode == "import") {
        if (!m_projects->appendSoundRecording(m_baseline, m_audio->asset, m_audio->format, m_fields.value("title").toString(),
            m_fields.value("source").toString(), m_fields.value("rights").toString(), m_fields.value("evidence").toString())) {
            fail("failed", m_projects->errorMessage()); return;
        }
        setState("completed", QStringLiteral("声音已保存为候选，请试听后采用。")); return;
    }
    QString error;
    if (!m_output.start(m_audio->format, m_audio->pcm, &error)) {
        setState("failed", error); return;
    }
    setState("playing", QStringLiteral("正在试听声音候选。") + m_audio->warning + m_output.warning());
}
void SoundAudioController::clearMixReport()
{
    if (busy() || m_report.isEmpty()) return;
    m_report.clear(); emit changed();
}
void SoundAudioController::cancel()
{
    if (m_thread) { m_cancelled->store(true); setState("cancelling", QStringLiteral("正在取消声音操作…")); return; }
    QString error;
    if (!m_output.stop(&error)) { setState("failed", error); return; }
    if (m_status == "playing") setState("cancelled", QStringLiteral("试听已停止。"));
}
} // 命名空间 sceneforge::media
