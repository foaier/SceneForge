#pragma once
#include <QDateTime>
#include <QVariantMap>

namespace sceneforge::project {
struct ProjectDraft;
// 授权记录不包含可复用克隆模型；确认来自用户声明，并非身份认证结果。
struct VoiceAuthorizationDraft {
    QString id;
    QVariantMap terms;
    QString confirmedDigest;
    QString confirmedAt;
    QString revokedAt;
    QString revocationReason;
    QVariantList assetLinks;
    bool operator==(const VoiceAuthorizationDraft&) const = default;
};
QVariantMap defaultVoiceAuthorizationTerms();
QVariantMap voiceAuthorizationMap(const VoiceAuthorizationDraft& record);
bool decodeVoiceAuthorization(const QVariantMap& value, VoiceAuthorizationDraft* record, QString* error);
bool validateVoiceAuthorizations(const ProjectDraft& draft, QString* error);
QString voiceAuthorizationDigest(const QVariantMap& terms);
QVariantMap evaluateVoiceAuthorization(const VoiceAuthorizationDraft& record, const QString& purpose,
    bool commercial, const QDateTime& now = QDateTime::currentDateTimeUtc());
QVariantList voiceAuthorizationAssets(const ProjectDraft& draft, const VoiceAuthorizationDraft& record);
QVariantList voiceAuthorizationWarnings(const ProjectDraft& draft, const QString& assetId, const QString& purpose);
}
