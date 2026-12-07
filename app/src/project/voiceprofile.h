#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace sceneforge::project {
struct ProjectDraft;

// 声音设定属于角色和语言；空剧集身份表示作品级，单集设定整体覆盖作品级设定。
struct VoiceProfileDraft {
    QString id;
    QString characterId;
    QString episodeId;
    QString language;
    QVariantMap settings;
    QVariantMap speechSelection;
    bool operator==(const VoiceProfileDraft&) const = default;
};

QStringList voiceSettingKeys();
bool validateVoiceSettings(const QVariantMap& settings, QString* error);
bool validateVoiceProfiles(const ProjectDraft& draft, QString* error);
QVariantMap voiceProfileMap(const VoiceProfileDraft& profile);
const VoiceProfileDraft* findVoiceProfile(const ProjectDraft& draft, const QString& characterId,
                                          const QString& language, const QString& episodeId);
const VoiceProfileDraft* effectiveVoiceProfile(const ProjectDraft& draft, const QString& characterId,
                                               const QString& language, const QString& episodeId);
void copyEpisodeVoiceProfiles(ProjectDraft* draft, const QString& sourceId, const QString& targetId);
bool mergeEpisodeVoiceProfiles(ProjectDraft* draft, const QString& sourceId,
                                const QString& targetId, QString* error);
} // 命名空间 sceneforge::project
