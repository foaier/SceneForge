#include "voiceprofile.h"
#include "projectdraft.h"
#include "speechselection.h"

#include <QSet>
#include <QUuid>
#include <algorithm>

namespace sceneforge::project {
QStringList voiceSettingKeys()
{
    return {QStringLiteral("traits"), QStringLiteral("pitch"), QStringLiteral("pace"),
        QStringLiteral("expression"), QStringLiteral("emotionRange"),
        QStringLiteral("dialogueExample"), QStringLiteral("pronunciation")};
}

bool validateVoiceSettings(const QVariantMap& settings, QString* error)
{
    const auto keys = voiceSettingKeys();
    for (auto it = settings.cbegin(); it != settings.cend(); ++it) {
        if (!keys.contains(it.key()) || it.value().metaType().id() != QMetaType::QString
            || it.value().toString().size() > 4000) {
            if (error) *error = QStringLiteral("声音设定包含未知字段、非文本值或超过 4000 字符的说明，原内容已保留。");
            return false;
        }
    }
    if (error) error->clear();
    return true;
}

const VoiceProfileDraft* findVoiceProfile(const ProjectDraft& draft, const QString& characterId,
                                          const QString& language, const QString& episodeId)
{
    const auto found = std::find_if(draft.voiceProfiles.cbegin(), draft.voiceProfiles.cend(),
        [&](const auto& profile) {
            return profile.characterId == characterId && profile.episodeId == episodeId
                && profile.language.compare(language.trimmed(), Qt::CaseInsensitive) == 0;
        });
    return found == draft.voiceProfiles.cend() ? nullptr : &*found;
}

const VoiceProfileDraft* effectiveVoiceProfile(const ProjectDraft& draft, const QString& characterId,
                                               const QString& language, const QString& episodeId)
{
    if (const auto* scoped = findVoiceProfile(draft, characterId, language, episodeId)) return scoped;
    return findVoiceProfile(draft, characterId, language, {});
}

QVariantMap voiceProfileMap(const VoiceProfileDraft& profile)
{
    QVariantMap result{{QStringLiteral("id"), profile.id}, {QStringLiteral("characterId"), profile.characterId},
        {QStringLiteral("episodeId"), profile.episodeId}, {QStringLiteral("language"), profile.language},
        {QStringLiteral("settings"), profile.settings}};
    if (!profile.speechSelection.isEmpty()) result.insert("speechSelection", profile.speechSelection);
    return result;
}

bool validateVoiceProfiles(const ProjectDraft& draft, QString* error)
{
    QSet<QString> characters, episodes, identities, scopes;
    for (const auto& item : draft.bibleItems)
        if (item.itemType == QStringLiteral("character")) characters.insert(item.id);
    for (const auto& episode : draft.episodes) episodes.insert(episode.id);
    for (const auto& profile : draft.voiceProfiles) {
        const QString scope = profile.characterId + QLatin1Char('/') + profile.episodeId
            + QLatin1Char('/') + profile.language.toCaseFolded();
        if (QUuid::fromString(profile.id).isNull() || identities.contains(profile.id)
            || !characters.contains(profile.characterId)
            || (!profile.episodeId.isEmpty() && !episodes.contains(profile.episodeId))
            || profile.language.trimmed().isEmpty() || profile.language.size() > 80
            || profile.language != profile.language.trimmed() || scopes.contains(scope)) {
            if (error) *error = QStringLiteral("角色声音设定的身份、语言或适用范围无效，原内容已保留。");
            return false;
        }
        if (!validateVoiceSettings(profile.settings, error) || !validateSpeechSelection(profile.speechSelection, error)) return false;
        identities.insert(profile.id);
        scopes.insert(scope);
    }
    if (error) error->clear();
    return true;
}

void copyEpisodeVoiceProfiles(ProjectDraft* draft, const QString& sourceId, const QString& targetId)
{
    QList<VoiceProfileDraft> copies;
    for (const auto& profile : draft->voiceProfiles) {
        if (profile.episodeId != sourceId) continue;
        auto copy = profile;
        copy.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        copy.episodeId = targetId;
        copies.append(copy);
    }
    draft->voiceProfiles.append(copies);
}

bool mergeEpisodeVoiceProfiles(ProjectDraft* draft, const QString& sourceId,
                                const QString& targetId, QString* error)
{
    // 不把两个不同的表演要求静默拼接成第三种声音；先让用户决定保留哪个覆盖。
    for (const auto& profile : draft->voiceProfiles) {
        if (profile.episodeId != sourceId && profile.episodeId != targetId) continue;
        const auto* source = effectiveVoiceProfile(*draft, profile.characterId, profile.language, sourceId);
        const auto* target = effectiveVoiceProfile(*draft, profile.characterId, profile.language, targetId);
        if ((source ? source->speechSelection : QVariantMap{}) != (target ? target->speechSelection : QVariantMap{})) {
            if (error) *error = QStringLiteral("两集同角色、同语言选择的系统声音或语速不同，请先统一后再合并。");
            return false;
        }
        for (const auto& key : voiceSettingKeys()) {
            const auto sourceValue = source ? source->settings.value(key).toString() : QString{};
            const auto targetValue = target ? target->settings.value(key).toString() : QString{};
            if (sourceValue != targetValue) {
                if (error) *error = QStringLiteral("两集同角色、同语言的有效声音设定不同（包含作品级继承）；请先统一声音设定，再合并。");
                return false;
            }
        }
    }
    auto merged = draft->voiceProfiles;
    for (auto it = merged.begin(); it != merged.end();) {
        if (it->episodeId != sourceId) { ++it; continue; }
        if (findVoiceProfile(*draft, it->characterId, it->language, targetId)) it = merged.erase(it);
        else { it->episodeId = targetId; ++it; }
    }
    draft->voiceProfiles = std::move(merged);
    return true;
}
} // 命名空间 sceneforge::project
