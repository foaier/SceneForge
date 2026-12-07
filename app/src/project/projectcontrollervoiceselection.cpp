#include "projectcontroller.h"
#include "speechselection.h"
#include <QJsonObject>
#include <QUuid>
#include <algorithm>

namespace sceneforge::project {
QVariantMap ProjectController::dialogueVoiceSelectionSnapshot(const QString& lineId, const QString& candidateId, bool episodeOnly) const
{
    const auto dialogue = dialogueAudioSnapshot(lineId);
    const auto line = dialogue.value("line").toMap();
    if (line.value("speakerKind") != "character" || line.value("characterMissing").toBool()) return {};
    const auto profile = voiceProfileSnapshot(line.value("characterId").toString(), line.value("language").toString(), episodeOnly);
    if (profile.isEmpty()) return {};
    for (const auto& value : dialogue.value("candidates").toList()) {
        const auto audio = value.toMap(), input = audio.value("inputSnapshot").toMap();
        if (audio.value("id") != candidateId || audio.value("generation").toMap().isEmpty() || audio.value("fileMissing").toBool()
            || audio.value("rightsStatus") == "unusable" || input.value("speakerKind") != "character"
            || input.value("characterId") != line.value("characterId")
            || input.value("language").toString().compare(line.value("language").toString(), Qt::CaseInsensitive) != 0) continue;
        return {{"dialogue", dialogue}, {"candidateId", candidateId}, {"profile", profile},
            {"selection", speechSelectionFromGeneration(audio.value("generation").toMap())}};
    }
    return {};
}
bool ProjectController::saveDialogueVoiceSelection(const QVariantMap& baseline)
{
    const auto line = baseline.value("dialogue").toMap().value("line").toMap();
    const auto current = dialogueVoiceSelectionSnapshot(line.value("id").toString(), baseline.value("candidateId").toString(),
        !baseline.value("profile").toMap().value("episodeId").toString().isEmpty());
    if (current.isEmpty() || QJsonObject::fromVariantMap(current) != QJsonObject::fromVariantMap(baseline)) {
        setError(QStringLiteral("对白、候选或角色设定已变化，请重新核对后选择声音。")); return false;
    }
    return updateVoiceSelection(current.value("profile").toMap(), current.value("selection").toMap());
}
bool ProjectController::clearVoiceSelection(const QVariantMap& baseline)
{ return updateVoiceSelection(baseline, {}); }
bool ProjectController::updateVoiceSelection(const QVariantMap& baseline, const QVariantMap& selection)
{
    if (!ensureNoPackageTask()) return false;
    const auto character = baseline.value("characterId").toString(), language = baseline.value("language").toString();
    const auto episode = baseline.value("episodeId").toString();
    const auto current = voiceProfileSnapshot(character, language, !episode.isEmpty());
    if (current.isEmpty() || QJsonObject::fromVariantMap(current) != QJsonObject::fromVariantMap(baseline)) {
        setError(QStringLiteral("角色声音设定已变化，请刷新后重新确认。")); return false;
    }
    if (current.value("readOnly").toBool()) { setError(QStringLiteral("此角色禁止改变，请先调整角色的确定性状态。")); return false; }
    QString error;
    if (!validateSpeechSelection(selection, &error)) { setError(error); return false; }
    auto candidate = m_draft;
    const auto id = current.value("profile").toMap().value("id").toString();
    auto found = std::find_if(candidate.voiceProfiles.begin(), candidate.voiceProfiles.end(), [&](const auto& item) { return item.id == id; });
    if (found == candidate.voiceProfiles.end()) {
        candidate.voiceProfiles.append({QUuid::createUuid().toString(QUuid::WithoutBraces), character, episode, language,
            current.value("effective").toMap().value("settings").toMap(), selection});
    } else found->speechSelection = selection;
    if (!m_repository.saveDraft(candidate, &error)) { setError(error); return false; }
    m_draft = std::move(candidate); ++m_structureRevision; markSaved(); emit draftChanged(); refreshHistory(); refreshStoryImpacts();
    setOperationMessage(selection.isEmpty() ? QStringLiteral("已清除该范围的系统声音选择，文字要求与既有音频保留。")
        : QStringLiteral("已保存该角色与语言的系统声音选择；已有音频不重做，请按提示复核。"));
    return true;
}
}
