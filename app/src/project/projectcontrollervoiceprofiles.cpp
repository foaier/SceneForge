#include "projectcontroller.h"

#include <QJsonObject>
#include <QUuid>
#include <algorithm>

namespace sceneforge::project {
QVariantList ProjectController::voiceProfiles() const
{
    QVariantList result;
    for (const auto& profile : m_draft.voiceProfiles) result.append(voiceProfileMap(profile));
    return result;
}

QVariantMap ProjectController::voiceProfileSnapshot(const QString& characterId,
                                                    const QString& language, bool episodeOnly) const
{
    if (!hasOpenProject() || !selectedEpisode() || language.trimmed().isEmpty() || language.size() > 80) return {};
    const auto character = std::find_if(m_draft.bibleItems.cbegin(), m_draft.bibleItems.cend(),
        [&](const auto& item) { return item.id == characterId && item.itemType == QStringLiteral("character"); });
    if (character == m_draft.bibleItems.cend()) return {};
    const QString scope = episodeOnly ? currentEpisodeId() : QString{};
    const auto* explicitProfile = findVoiceProfile(m_draft, characterId, language, scope);
    const auto* effective = effectiveVoiceProfile(m_draft, characterId, language, scope);
    return {{QStringLiteral("projectId"), currentProjectId()},
        {QStringLiteral("selectedEpisodeId"), currentEpisodeId()},
        {QStringLiteral("episodeId"), scope}, {QStringLiteral("characterId"), characterId},
        {QStringLiteral("characterName"), character->name}, {QStringLiteral("language"), language.trimmed()},
        {QStringLiteral("readOnly"), character->certaintyStatus == QStringLiteral("immutable")},
        {QStringLiteral("scopeLabel"), episodeOnly ? QStringLiteral("仅本集：") + currentEpisodeTitle() : QStringLiteral("全作品，各集沿用")},
        {QStringLiteral("profile"), explicitProfile ? voiceProfileMap(*explicitProfile) : QVariantMap{}},
        {QStringLiteral("effective"), effective ? voiceProfileMap(*effective) : QVariantMap{}},
        {QStringLiteral("inherited"), episodeOnly && !explicitProfile && effective}};
}

bool ProjectController::saveVoiceProfile(const QVariantMap& baseline, const QVariantMap& settings, bool restoreInherited)
{
    if (!ensureNoPackageTask()) return false;
    const QString characterId = baseline.value(QStringLiteral("characterId")).toString();
    const QString language = baseline.value(QStringLiteral("language")).toString();
    const QString episodeId = baseline.value(QStringLiteral("episodeId")).toString();
    const auto current = voiceProfileSnapshot(characterId, language, !episodeId.isEmpty());
    if (current.isEmpty() || QJsonObject::fromVariantMap(current) != QJsonObject::fromVariantMap(baseline)) {
        setError(QStringLiteral("作品、角色或声音设定已变化，请重新打开声音设定；窗口中的修改尚未保存。"));
        return false;
    }
    if (current.value(QStringLiteral("readOnly")).toBool()) {
        setError(QStringLiteral("此角色禁止改变，请先调整角色的确定性状态。"));
        return false;
    }
    if (restoreInherited && episodeId.isEmpty()) {
        setError(QStringLiteral("只有单集覆盖可以恢复为作品级声音设定。"));
        return false;
    }
    QString error;
    if (!validateVoiceSettings(settings, &error)) { setError(error); return false; }
    auto candidate = m_draft;
    const auto found = std::find_if(candidate.voiceProfiles.begin(), candidate.voiceProfiles.end(),
        [&](const auto& item) { return item.id == current.value(QStringLiteral("profile")).toMap().value(QStringLiteral("id")).toString(); });
    if (restoreInherited) {
        if (found != candidate.voiceProfiles.end()) candidate.voiceProfiles.erase(found);
    } else {
        QVariantMap normalized;
        for (const auto& key : voiceSettingKeys()) normalized.insert(key, settings.value(key, QStringLiteral("")));
        if (found == candidate.voiceProfiles.end()) {
            candidate.voiceProfiles.append({QUuid::createUuid().toString(QUuid::WithoutBraces),
                characterId, episodeId, language, normalized, current.value("effective").toMap().value("speechSelection").toMap()});
        } else found->settings = normalized;
    }
    if (!m_repository.saveDraft(candidate, &error)) { setError(error); return false; }
    m_draft = std::move(candidate);
    ++m_structureRevision;
    markSaved();
    emit draftChanged();
    refreshHistory();
    refreshStoryImpacts();
    setOperationMessage(restoreInherited ? QStringLiteral("本集已恢复沿用作品级声音设定。") : QStringLiteral("角色声音设定已保存。"));
    return true;
}
} // 命名空间 sceneforge::project
