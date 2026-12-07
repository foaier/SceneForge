#include "speechgenerationcontroller.h"
#include "speechplan.h"
#include "../project/projectcontroller.h"
#include <QJsonObject>
#include <algorithm>

namespace sceneforge::media {
SpeechGenerationController::SpeechGenerationController(project::ProjectController* projects, QObject* parent)
    : QObject(parent), m_projects(projects), m_output(this), m_settings(loadSpeechSettings())
{
    m_timeout.setSingleShot(true); m_timeout.setInterval(60000);
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        m_timedOut = true;
        if (m_cancelled) m_cancelled->store(true);
        setState("cancelling", QStringLiteral("本机任务超时，正在等待当前操作停止…"));
    });
    connect(&m_output, &platform::PcmAudioOutput::finished, this, [this] { setState("ready", QStringLiteral("试听结束，可保留为候选或放弃。")); });
    connect(&m_output, &platform::PcmAudioOutput::failed, this, [this](const QString& error) { setState("failed", error); });
    connect(projects, &project::ProjectController::audioPlaybackRequested, this, [this](QObject* owner) { if (owner != this && busy()) cancel(); });
    const auto changed = [this] {
        if (m_committing || m_baseline.isEmpty() || current()) return;
        discard(); m_baseline.clear();
        setState(m_thread ? "cancelling" : "stale", QStringLiteral("作品、对白或候选已变化，请重新打开生成窗口；旧结果不会写入。"));
    };
    connect(projects, &project::ProjectController::projectChanged, this, changed);
    connect(projects, &project::ProjectController::episodeChanged, this, changed);
    connect(projects, &project::ProjectController::draftChanged, this, changed);
}
SpeechGenerationController::~SpeechGenerationController()
{
    discard();
    if (m_thread) { m_thread->wait(); cleanImported(); delete m_thread; if (m_operation != Operation::Refresh) m_projects->endAudioIo(); }
}
bool SpeechGenerationController::busy() const { return m_thread || m_output.playing(); }
void SpeechGenerationController::setState(const QString& status, const QString& message) { m_status = status; m_message = message; emit changed(); }
QVariantList SpeechGenerationController::voices() const
{
    QVariantList result;
    for (const auto& voice : m_voices) result.append(QVariantMap{{"id", voice.id}, {"name", voice.name},
        {"language", voice.language}, {"label", voice.name + " · " + voice.language}});
    return result;
}
QString SpeechGenerationController::defaultVoiceId() const
{
    const auto found = std::find(m_voices.cbegin(), m_voices.cend(), m_settings.voice);
    return found == m_voices.cend() ? QString{} : found->id;
}
platform::NativeSpeechVoice SpeechGenerationController::voiceIdentity(const QString& id) const
{
    const auto found = std::find_if(m_voices.cbegin(), m_voices.cend(), [&](const auto& voice) { return voice.id == id; });
    return found == m_voices.cend() ? platform::NativeSpeechVoice{} : *found;
}
QVariantMap SpeechGenerationController::preferredVoice(const QString& characterId, const QString& language) const
{
    const auto profile = m_projects->voiceProfileSnapshot(characterId, language, true).value("effective").toMap();
    auto selection = profile.value("speechSelection").toMap();
    QString source;
    if (!selection.isEmpty()) {
        source = profile.value("episodeId").toString().isEmpty() ? QStringLiteral("角色的作品级选择") : QStringLiteral("角色的本集覆盖");
    } else {
        selection = {{"backend", "windows_sapi_desktop"}, {"voiceId", m_settings.voice.id}, {"voiceName", m_settings.voice.name},
            {"voiceLanguage", m_settings.voice.language}, {"engineId", m_settings.voice.engineId}, {"rate", m_settings.rate}};
        source = QStringLiteral("应用默认设置");
    }
    // 身份变化或声音缺失时保留选择并提示，不回退到其他声音。
    const platform::NativeSpeechVoice identity{selection.value("voiceId").toString(), selection.value("voiceName").toString(),
        selection.value("voiceLanguage").toString(), selection.value("engineId").toString()};
    selection.insert("available", !identity.id.isEmpty() && voiceIdentity(identity.id) == identity);
    selection.insert("sourceLabel", source);
    return selection;
}
bool SpeechGenerationController::generateConfirmedVoice(const platform::NativeSpeechVoice& voice, int rate, bool confirmed)
{
    if (busy()) return false;
    if (voice.id.isEmpty() || voiceIdentity(voice.id) != voice) {
        setState("failed", QStringLiteral("系统声音信息在确认后变化，请刷新声音列表并重新核对，未替换为其他声音。")); return false;
    }
    return generate(voice.id, rate, confirmed);
}
QVariantMap SpeechGenerationController::previewInfo() const
{
    if (!m_preview) return {};
    auto result = m_preview->provenance;
    result.insert("bytes", m_preview->bytes);
    result.insert("durationMilliseconds", m_preview->format.durationMilliseconds());
    return result;
}
bool SpeechGenerationController::current() const
{
    return !m_baseline.isEmpty() && m_projectId == m_projects->currentProjectId() && m_root == m_projects->currentProjectPath()
        && m_episodeId == m_projects->currentEpisodeId()
        && QJsonObject::fromVariantMap(m_baseline) == QJsonObject::fromVariantMap(m_projects->dialogueAudioSnapshot(m_lineId));
}
bool SpeechGenerationController::begin(Operation operation)
{
    if (busy()) return false;
    if (operation != Operation::Refresh) {
        if (!current()) { setState("stale", QStringLiteral("对白或候选已变化，请重新打开生成窗口。")); return false; }
        if (!m_projects->beginAudioIo()) { setState("failed", m_projects->errorMessage()); return false; }
        emit m_projects->audioPlaybackRequested(this);
    }
    m_operation = operation; m_discardRequested = false; m_timedOut = false;
    m_cancelled = std::make_shared<std::atomic_bool>(false); m_ioResult.reset();
    m_timeout.start();
    return true;
}
bool SpeechGenerationController::refreshVoices()
{
    if (!begin(Operation::Refresh)) return false;
    m_voiceResult = std::make_shared<platform::NativeSpeechVoices>();
    m_thread = QThread::create([result = m_voiceResult, stop = m_cancelled] { *result = platform::installedNativeSpeechVoices(*stop); });
    connect(m_thread, &QThread::finished, this, &SpeechGenerationController::finish);
    setState("refreshing", QStringLiteral("正在读取已安装的 Windows 系统声音…")); m_thread->start(); return true;
}
bool SpeechGenerationController::saveDefaults(const QString& voiceId, int rate)
{
    if (busy()) return false;
    const auto voice = std::find_if(m_voices.cbegin(), m_voices.cend(), [&](const auto& item) { return item.id == voiceId; });
    if (voice == m_voices.cend() || rate < -10 || rate > 10) { setState("failed", QStringLiteral("请选择当前可用的系统声音与 -10 至 10 语速。")); return false; }
    QString error; SpeechSettings settings{*voice, rate};
    if (!saveSpeechSettings(settings, &error)) { setState("failed", error); return false; }
    m_settings = settings; emit settingsChanged(); setState("configured", QStringLiteral("默认声音和语速已保存；每次任务仍可临时更换。")); return true;
}
bool SpeechGenerationController::prepare(const QString& lineId)
{
    if (busy()) return false;
    discard();
    m_baseline = m_projects->dialogueAudioSnapshot(lineId); m_lineId = lineId;
    m_projectId = m_projects->currentProjectId(); m_episodeId = m_projects->currentEpisodeId(); m_root = m_projects->currentProjectPath();
    if (m_baseline.isEmpty()) { setState("failed", QStringLiteral("请选择仍存在的对白。")); return false; }
    setState("prepared", QStringLiteral("请核对台词、声音及能力限制，再生成试听预览。")); return true;
}
bool SpeechGenerationController::generate(const QString& voiceId, int rate, bool limitationsAcknowledged)
{
    if (busy()) return false;
    if (!current()) { setState("stale", QStringLiteral("对白或候选已变化，请重新列出范围并核对台词。")); return false; }
    if (m_preview) { setState("failed", QStringLiteral("请先保留或放弃当前预览，再重新生成。")); return false; }
    const auto voice = std::find_if(m_voices.cbegin(), m_voices.cend(), [&](const auto& item) { return item.id == voiceId; });
    const auto text = m_baseline.value("input").toMap().value("text").toString();
    const auto input = m_baseline.value("input").toMap(), plan = input.value("speechPlan").toMap();
    QString planError;
    if (!validateSpeechPlan(plan, &planError) || !speechPlanMatches(plan, text, input.value("language").toString())) {
        setState("failed", planError.isEmpty() ? QStringLiteral("本句台词或语言已变化，请在朗读控制中重新确认或清除旧计划。") : planError); return false;
    }
    if (!plan.isEmpty() && voice != m_voices.cend() && !QStringList{"zh-CN", "en-US"}.contains(voice->language)) {
        setState("failed", QStringLiteral("该声音语言尚未验证结构化朗读控制，请选用中文/英文系统声音，或先清除本句控制。")); return false;
    }
    if (voice == m_voices.cend() || rate < -10 || rate > 10 || !limitationsAcknowledged || text.trimmed().isEmpty()
        || text.size() > 2000 || text.contains(QChar(0)) || m_baseline.value("candidates").toList().size() >= 50) {
        setState("failed", QStringLiteral("请选择可用声音，核对能力限制；台词须为 1–2000 字符，每句最多 50 个候选。")); return false;
    }
    if (!begin(Operation::Generate)) return false;
    m_generated = std::make_shared<SpeechPreview>();
    m_thread = QThread::create([result = m_generated, stop = m_cancelled, voice = *voice, text, rate, plan] {
        *result = generateSpeechPreview(voice, text, rate, *stop, plan);
    });
    connect(m_thread, &QThread::finished, this, &SpeechGenerationController::finish);
    setState("generating", QStringLiteral("正在本机生成预览，不会自动保留或采用…")); m_thread->start(); return true;
}
bool SpeechGenerationController::preview()
{
    if (!m_preview || !begin(Operation::Read)) return false;
    m_ioResult = std::make_shared<DialogueAudioJobResult>();
    m_thread = QThread::create([result = m_ioResult, preview = m_preview, stop = m_cancelled] { *result = readSpeechPreview(*preview, *stop); });
    connect(m_thread, &QThread::finished, this, &SpeechGenerationController::finish);
    setState("reading", QStringLiteral("正在读取试听预览…")); m_thread->start(); return true;
}
bool SpeechGenerationController::retain(const QString& title)
{
    if (busy() || !m_preview) return false;
    if (title.trimmed().isEmpty() || title.size() > 200) { setState("failed", QStringLiteral("请填写 1–200 字符的候选名称。")); return false; }
    if (!begin(Operation::Retain)) return false;
    m_title = title; m_ioResult = std::make_shared<DialogueAudioJobResult>();
    m_thread = QThread::create([result = m_ioResult, preview = m_preview, root = m_root, stop = m_cancelled] { *result = retainSpeechPreview(root, *preview, *stop); });
    connect(m_thread, &QThread::finished, this, &SpeechGenerationController::finish);
    setState("retaining", QStringLiteral("正在校验并保留新候选…")); m_thread->start(); return true;
}
void SpeechGenerationController::cleanImported()
{
    if (m_operation == Operation::Retain && m_ioResult && !m_ioResult->asset.id.isEmpty()
        && !removeUnregisteredRecording(m_root, m_ioResult->asset))
        m_message += QStringLiteral(" 未登记的声音副本未能清理，请检查作品录音目录。");
}
void SpeechGenerationController::finish()
{
    m_timeout.stop();
    m_thread->deleteLater(); m_thread = nullptr;
    if (m_operation != Operation::Refresh) m_projects->endAudioIo();
    if (m_cancelled->load() || (m_operation != Operation::Refresh && !current())) {
        setState(m_timedOut ? "failed" : "cancelled", m_timedOut ? QStringLiteral("本机任务已超时，结果未写入。") : QStringLiteral("操作已取消或对白变化，结果未写入。")); cleanImported();
        m_generated.reset(); if (m_discardRequested || !current()) m_preview.reset(); emit changed(); return;
    }
    if (m_operation == Operation::Refresh) {
        m_voices = m_voiceResult->voices;
        emit voicesChanged(); emit settingsChanged();
        setState(m_voiceResult->error.isEmpty() ? "configured" : "failed", !m_voiceResult->error.isEmpty() ? m_voiceResult->error
            : m_voices.isEmpty() ? QStringLiteral("没有可用的 Windows 系统桌面声音；可继续手工编辑和导入录音。") : QStringLiteral("系统声音已刷新，请选择声音。")); return;
    }
    if (m_operation == Operation::Generate) {
        if (!m_generated->error.isEmpty() || m_generated->provenance.isEmpty()) { setState("failed", m_generated->error); m_generated.reset(); return; }
        m_preview = std::move(m_generated); setState("ready", QStringLiteral("预览已生成，尚未写入作品。试听后可保留为候选。")); return;
    }
    if (!m_ioResult->success) { setState("failed", m_ioResult->error); cleanImported(); emit changed(); return; }
    if (m_operation == Operation::Read) {
        QString error;
        if (!m_output.start(m_ioResult->format, m_ioResult->pcm, &error)) { setState("failed", error); return; }
        setState("playing", QStringLiteral("正在试听本机生成的预览。") + m_output.warning()); return;
    }
    m_committing = true;
    const auto& origin = m_preview->provenance;
    const bool saved = m_projects->appendDialogueRecording(m_baseline, m_ioResult->asset, m_ioResult->format, m_title,
        QStringLiteral("Windows 系统声音：%1（%2）；商业使用权待确认。").arg(origin.value("voiceName").toString(), origin.value("voiceLanguage").toString()),
        "unknown", {}, origin);
    m_committing = false;
    if (!saved) { setState("failed", m_projects->errorMessage()); cleanImported(); emit changed(); return; }
    m_preview.reset(); m_baseline = m_projects->dialogueAudioSnapshot(m_lineId);
    setState("completed", QStringLiteral("已保留为新候选，尚未采用；生成来源和参数已记录，使用权待确认。"));
}
void SpeechGenerationController::cancel()
{
    if (m_thread) { m_cancelled->store(true); setState("cancelling", QStringLiteral("正在等待本机任务停止…")); return; }
    QString error;
    if (!m_output.stop(&error)) { setState("failed", error); return; }
    if (m_status == "playing") setState("ready", QStringLiteral("试听已停止，预览仍保留。"));
}
void SpeechGenerationController::discard()
{
    m_discardRequested = true; cancel();
    if (!m_thread) { m_preview.reset(); m_generated.reset(); setState("idle", QStringLiteral("未保留的预览已放弃。")); }
}
}
