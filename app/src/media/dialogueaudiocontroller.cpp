#include "dialogueaudiocontroller.h"
#include "dialoguecandidate.h"
#include "wavestreamjob.h"
#include "../project/projectcontroller.h"
#include <QJsonObject>

namespace sceneforge::media {
DialogueAudioController::DialogueAudioController(project::ProjectController* projects, QObject* parent)
    : QObject(parent), m_projects(projects), m_output(this)
{
    connect(projects, &project::ProjectController::audioPlaybackRequested, this, [this](QObject* owner) {
        if (owner != this && busy()) cancel();
    });
    m_timeout.setSingleShot(true);
    m_timeout.setInterval(60000);
    connect(&m_timeout, &QTimer::timeout, this, [this] { m_timedOut = true; if (m_cancelled) m_cancelled->store(true); });
    connect(&m_output, &platform::PcmAudioOutput::finished, this, [this] {
        if (m_sequence.isEmpty()) setState("completed", QStringLiteral("试听已结束。") + m_result->warning + m_output.warning());
        else { const auto next = m_sequence.takeFirst(); startPreview(next.first, next.second); }
    });
    connect(&m_output, &platform::PcmAudioOutput::failed, this, [this](const QString& error) { m_sequence.clear(); setState("failed", error); });
    const auto contextChanged = [this] {
        if (!busy()) return;
        if (m_projects->currentProjectId() != m_projectId || m_projects->currentEpisodeId() != m_episodeId) { cancel(); return; }
        if (m_thread && QJsonObject::fromVariantMap(m_baseline) != QJsonObject::fromVariantMap(m_projects->dialogueAudioSnapshot(m_lineId))) cancel();
    };
    connect(projects, &project::ProjectController::projectChanged, this, contextChanged);
    connect(projects, &project::ProjectController::episodeChanged, this, contextChanged);
    connect(projects, &project::ProjectController::draftChanged, this, contextChanged);
}
DialogueAudioController::~DialogueAudioController()
{
    cancel();
    if (m_thread) {
        m_thread->wait();
        if (m_importing && !m_result->asset.id.isEmpty()) removeUnregisteredRecording(m_root, m_result->asset);
        delete m_thread;
        m_projects->endAudioIo();
    }
}
bool DialogueAudioController::busy() const { return m_thread || m_status == "playing" || m_output.playing(); }
QString DialogueAudioController::status() const { return m_status; }
QString DialogueAudioController::message() const { return m_message; }
QString DialogueAudioController::activeLineId() const { return m_lineId; }
void DialogueAudioController::setState(const QString& status, const QString& message) { m_status = status; m_message = message; emit changed(); }

bool DialogueAudioController::importRecording(const QString& lineId, const QUrl& source, const QString& title,
    const QString& description, const QString& rightsStatus, const QString& rightsEvidence)
{
    if (busy()) return false;
    const auto baseline = m_projects->dialogueAudioSnapshot(lineId);
    if (baseline.isEmpty() || !source.isLocalFile() || title.trimmed().isEmpty() || title.size() > 200
        || description.trimmed().isEmpty() || description.size() > 4000 || rightsEvidence.size() > 4000
        || !QStringList{"unknown", "pending", "authorized", "restricted", "unusable"}.contains(rightsStatus)
        || (rightsStatus == "authorized" && rightsEvidence.trimmed().isEmpty()) || baseline.value("candidates").toList().size() >= 50) {
        setState("failed", QStringLiteral("请选择有效对白与本机 WAV，填写名称、来源和授权信息；每句最多 50 个候选。")); return false;
    }
    if (!m_projects->beginAudioIo()) { setState("failed", m_projects->errorMessage()); return false; }
    emit m_projects->audioPlaybackRequested(this);
    m_importing = true; m_timedOut = false; m_baseline = baseline; m_lineId = lineId;
    m_root = m_projects->currentProjectPath(); m_projectId = m_projects->currentProjectId(); m_episodeId = m_projects->currentEpisodeId();
    m_importFields = {{"title", title}, {"description", description}, {"rightsStatus", rightsStatus}, {"rightsEvidence", rightsEvidence}};
    m_cancelled = std::make_shared<std::atomic_bool>(false); m_result = std::make_shared<DialogueAudioJobResult>();
    m_thread = QThread::create([root = m_root, path = source.toLocalFile(), cancelled = m_cancelled, result = m_result] {
        *result = importDialogueRecording(root, path, *cancelled);
    });
    connect(m_thread, &QThread::finished, this, &DialogueAudioController::finishJob);
    setState("importing", QStringLiteral("正在复制并校验录音，原文件不会被修改。"));
    m_timeout.start(); m_thread->start();
    return true;
}
bool DialogueAudioController::preview(const QString& lineId, const QString& candidateId)
{
    if (busy()) return false;
    m_sequence.clear();
    return startPreview(lineId, candidateId);
}
bool DialogueAudioController::previewWhole(const QString& lineId, const QString& candidateId)
{
    if (busy()) return false;
    m_sequence.clear();
    return startPreview(lineId, candidateId, true);
}
bool DialogueAudioController::previewSequence(const QString& language)
{
    if (busy()) return false;
    m_sequence.clear();
    for (const auto& value : m_projects->dialogueLines()) {
        const auto line = value.toMap();
        if (line.value("language").toString().trimmed().compare(language.trimmed(), Qt::CaseInsensitive) != 0) continue;
        QString accepted;
        for (const auto& candidate : line.value("audioCandidates").toList())
            if (candidate.toMap().value("status") == "accepted") accepted = candidate.toMap().value("id").toString();
        if (accepted.isEmpty()) { m_sequence.clear(); setState("failed", QStringLiteral("本集仍有对白未选择采用的录音，请逐句选择后再顺序试听。")); return false; }
        m_sequence.append({line.value("id").toString(), accepted});
    }
    if (m_sequence.isEmpty()) { setState("failed", QStringLiteral("本集尚无可试听的对白。")); return false; }
    const auto first = m_sequence.takeFirst();
    return startPreview(first.first, first.second);
}
bool DialogueAudioController::startPreview(const QString& lineId, const QString& candidateId, bool whole)
{
    const auto baseline = m_projects->dialogueAudioSnapshot(lineId);
    QVariantMap candidate;
    for (const auto& value : baseline.value("candidates").toList())
        if (value.toMap().value("id") == candidateId) candidate = value.toMap();
    if (baseline.isEmpty() || candidate.isEmpty()) { m_sequence.clear(); setState("failed", QStringLiteral("对白或音频候选不存在。")); return false; }
    project::DialogueAudioDraft audio;
    QString error;
    if (!decodeDialogueCandidate(candidate, &audio, &error) || !m_projects->beginAudioIo()) {
        m_sequence.clear(); setState("failed", error.isEmpty() ? m_projects->errorMessage() : error); return false;
    }
    emit m_projects->audioPlaybackRequested(this);
    if (whole) { audio.firstFrame = 0; audio.endFrame = audio.format.frameCount; }
    m_importing = false; m_timedOut = false; m_baseline = baseline; m_lineId = lineId;
    m_root = m_projects->currentProjectPath(); m_projectId = m_projects->currentProjectId(); m_episodeId = m_projects->currentEpisodeId();
    m_cancelled = std::make_shared<std::atomic_bool>(false); m_result = std::make_shared<DialogueAudioJobResult>();
    m_thread = QThread::create([this, root = m_root, asset = candidate.value("asset").toMap(), audio, cancelled = m_cancelled, result = m_result] {
        if ((audio.endFrame - audio.firstFrame) * audio.format.frameBytes <= 32LL * 1024 * 1024) {
            *result = readRecordingFrames(root, asset, audio.format, audio.firstFrame, audio.endFrame, *cancelled);
            return;
        }
        const auto streamed = playWaveStream(root, asset, audio.format, audio.firstFrame, audio.endFrame, *cancelled,
            [this, cancelled](bool playing) {
                QMetaObject::invokeMethod(this, [this, cancelled, playing] {
                    if (m_cancelled != cancelled || cancelled->load() || !m_thread) return;
                    if (playing) { m_timeout.stop(); setState("playing", QStringLiteral("正在流式试听长录音，可随时停止。")); }
                    else { m_timeout.start(); setState("reading", QStringLiteral("播放结束，正在复核声音原件…")); }
                }, Qt::QueuedConnection);
            });
        result->success = streamed.success; result->error = streamed.error;
        result->warning = streamed.warning;
        result->streamed = true; result->playbackCleanupFailed = streamed.cleanupFailed;
    });
    connect(m_thread, &QThread::finished, this, &DialogueAudioController::finishJob);
    setState("reading", QStringLiteral("正在校验并读取试听片段。"));
    m_timeout.start(); m_thread->start();
    return true;
}
void DialogueAudioController::finishJob()
{
    m_timeout.stop();
    m_thread->deleteLater(); m_thread = nullptr;
    m_projects->endAudioIo();
    const auto discard = [&] {
        if (m_importing && !m_result->asset.id.isEmpty() && !removeUnregisteredRecording(m_root, m_result->asset))
            m_message += QStringLiteral(" 未登记的录音副本未能清理，请检查作品录音目录。");
        m_sequence.clear(); emit changed();
    };
    if (m_result->playbackCleanupFailed) { setState("failed", m_result->error); discard(); return; }
    if (m_cancelled->load()) { setState(m_timedOut ? "failed" : "cancelled", m_timedOut ? QStringLiteral("录音操作超时，未采用结果。") : QStringLiteral("录音操作已取消，原件及既有候选保持不变。")); discard(); return; }
    if (!m_result->success) { setState("failed", m_result->error); discard(); return; }
    if (QJsonObject::fromVariantMap(m_baseline) != QJsonObject::fromVariantMap(m_projects->dialogueAudioSnapshot(m_lineId))) {
        setState("failed", QStringLiteral("作品或对白已变化，已丢弃旧任务结果。")); discard(); return;
    }
    if (m_result->streamed) {
        if (m_sequence.isEmpty()) setState("completed", QStringLiteral("长录音试听已结束，原件复核通过。") + m_result->warning);
        else { const auto next = m_sequence.takeFirst(); startPreview(next.first, next.second); }
    } else if (m_importing) {
        const bool saved = m_projects->appendDialogueRecording(m_baseline, m_result->asset, m_result->format,
            m_importFields.value("title").toString(), m_importFields.value("description").toString(),
            m_importFields.value("rightsStatus").toString(), m_importFields.value("rightsEvidence").toString());
        if (!saved) { setState("failed", m_projects->errorMessage()); discard(); return; }
        setState("completed", QStringLiteral("录音候选已保存，尚未设为采用版本。"));
    } else {
        QString error;
        if (!m_output.start(m_result->format, m_result->pcm, &error)) { m_sequence.clear(); setState("failed", error); return; }
        setState("playing", (m_sequence.isEmpty() ? QStringLiteral("正在试听选定录音片段。") : QStringLiteral("正在顺序试听，之后还有 %1 句。").arg(m_sequence.size())) + m_result->warning + m_output.warning());
    }
}
void DialogueAudioController::cancel()
{
    m_sequence.clear();
    if (m_thread) { m_cancelled->store(true); setState("cancelling", QStringLiteral("正在取消录音操作…")); }
    else {
        QString error;
        if (!m_output.stop(&error)) { setState("failed", error); return; }
        if (m_status == "playing") setState("cancelled", QStringLiteral("试听已停止。"));
    }
}
} // 命名空间 sceneforge::media
