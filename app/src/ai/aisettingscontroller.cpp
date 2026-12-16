#include "aisettingscontroller.h"

#include "aiserviceprofile.h"

#include <QSettings>
#include <QUuid>

namespace sceneforge::ai {
namespace {

QVariantMap profileValues(const AiServiceProfile& profile)
{
    return profile.toVariantMap(false);
}

} // namespace

AiSettingsController::AiSettingsController(AiCredentialStore* credentialStore,
                                           QObject* parent)
    : QObject(parent), m_credentialStore(credentialStore)
{
    loadProfiles();
}

QVariantList AiSettingsController::profiles() const
{
    QVariantList result;
    result.reserve(m_profiles.size());
    for (const QVariant& value : m_profiles) {
        const AiServiceProfile profile = AiServiceProfile::fromVariantMap(value.toMap());
        QVariantMap profileMap = profile.toVariantMap(m_credentialStore
                                                          && m_credentialStore->contains(
                                                              profile.id));
        profileMap.insert(QStringLiteral("isDefault"),
                          profile.capability == QStringLiteral("text")
                              ? profile.id == m_defaultTextServiceId
                              : profile.capability == QStringLiteral("image")
                                  ? profile.id == m_defaultImageServiceId
                                  : profile.id == m_defaultVideoServiceId);
        profileMap.insert(QStringLiteral("requiresAuthorization"),
                          !profile.usesLoopbackEndpoint());
        profileMap.insert(QStringLiteral("authorized"), isServiceAuthorized(profile.id));
        result.append(profileMap);
    }
    return result;
}

QString AiSettingsController::defaultTextServiceId() const
{
    return m_defaultTextServiceId;
}

QString AiSettingsController::defaultImageServiceId() const
{
    return m_defaultImageServiceId;
}

QString AiSettingsController::defaultVideoServiceId() const
{
    return m_defaultVideoServiceId;
}

QString AiSettingsController::lastProfileId() const
{
    return m_lastProfileId;
}

QString AiSettingsController::errorMessage() const
{
    return m_errorMessage;
}

QString AiSettingsController::upsertProfile(const QVariantMap& values)
{
    const QVariantList previousProfiles = m_profiles;
    const QString previousTextDefault = m_defaultTextServiceId;
    const QString previousImageDefault = m_defaultImageServiceId;
    const QString previousVideoDefault = m_defaultVideoServiceId;
    const QString previousLastProfileId = m_lastProfileId;
    AiServiceProfile profile = AiServiceProfile::fromVariantMap(values);
    if (profile.id.isEmpty()) {
        profile.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    }

    QString validationError;
    if (!profile.isValid(&validationError)) {
        setError(validationError);
        return {};
    }

    const int existingIndex = indexOfProfile(profile.id);
    if (existingIndex >= 0) {
        const AiServiceProfile previous = AiServiceProfile::fromVariantMap(
            m_profiles.at(existingIndex).toMap());
        if (previous.capability != profile.capability) {
            if (m_defaultTextServiceId == profile.id) {
                m_defaultTextServiceId.clear();
            }
            if (m_defaultImageServiceId == profile.id) {
                m_defaultImageServiceId.clear();
            }
            if (m_defaultVideoServiceId == profile.id) {
                m_defaultVideoServiceId.clear();
            }
        }
        m_profiles[existingIndex] = profileValues(profile);
    } else {
        m_profiles.append(profileValues(profile));
    }

    m_lastProfileId = profile.id;
    QString persistenceError;
    if (!saveProfiles(&persistenceError)) {
        m_profiles = previousProfiles;
        m_defaultTextServiceId = previousTextDefault;
        m_defaultImageServiceId = previousImageDefault;
        m_defaultVideoServiceId = previousVideoDefault;
        m_lastProfileId = previousLastProfileId;
        setError(persistenceError);
        emit profilesChanged();
        return {};
    }
    setError({});
    emit profilesChanged();
    return profile.id;
}

bool AiSettingsController::removeProfile(const QString& profileId)
{
    const int index = indexOfProfile(profileId);
    if (index < 0) {
        setError(QStringLiteral("找不到要删除的服务配置。"));
        return false;
    }

    const QVariantList previousProfiles = m_profiles;
    const QString previousTextDefault = m_defaultTextServiceId;
    const QString previousImageDefault = m_defaultImageServiceId;
    const QString previousVideoDefault = m_defaultVideoServiceId;
    const QString previousLastProfileId = m_lastProfileId;
    const bool hadCredential = m_credentialStore
                               && m_credentialStore->contains(profileId);
    QString previousSecret;
    QString credentialError;
    if (hadCredential
        && !m_credentialStore->retrieve(profileId, &previousSecret, &credentialError)) {
        setError(credentialError);
        return false;
    }
    if (hadCredential && !m_credentialStore->remove(profileId, &credentialError)) {
        setError(credentialError);
        return false;
    }

    m_profiles.removeAt(index);
    if (m_defaultTextServiceId == profileId) {
        m_defaultTextServiceId.clear();
    }
    if (m_defaultImageServiceId == profileId) {
        m_defaultImageServiceId.clear();
    }
    if (m_defaultVideoServiceId == profileId) {
        m_defaultVideoServiceId.clear();
    }
    if (m_lastProfileId == profileId) {
        m_lastProfileId.clear();
    }
    QString persistenceError;
    if (!saveProfiles(&persistenceError)) {
        m_profiles = previousProfiles;
        m_defaultTextServiceId = previousTextDefault;
        m_defaultImageServiceId = previousImageDefault;
        m_defaultVideoServiceId = previousVideoDefault;
        m_lastProfileId = previousLastProfileId;
        if (hadCredential
            && !m_credentialStore->store(profileId, previousSecret, &credentialError)) {
            persistenceError += QStringLiteral(" 恢复原密钥失败：") + credentialError;
        }
        setError(persistenceError);
        emit profilesChanged();
        return false;
    }
    setError({});
    emit profilesChanged();
    return true;
}

bool AiSettingsController::setDefaultService(const QString& capability,
                                             const QString& profileId)
{
    const QString previousTextDefault = m_defaultTextServiceId;
    const QString previousImageDefault = m_defaultImageServiceId;
    const QString previousVideoDefault = m_defaultVideoServiceId;
    if (capability != QStringLiteral("text") && capability != QStringLiteral("image")
        && capability != QStringLiteral("video")) {
        setError(QStringLiteral("默认服务能力必须是文本、图片或视频。"));
        return false;
    }
    if (!profileId.isEmpty()) {
        const int index = indexOfProfile(profileId);
        if (index < 0
            || m_profiles.at(index).toMap().value(QStringLiteral("capability")).toString()
                   != capability) {
            setError(QStringLiteral("所选服务与默认能力不匹配。"));
            return false;
        }
    }

    if (capability == QStringLiteral("text")) {
        m_defaultTextServiceId = profileId;
    } else {
        if (capability == QStringLiteral("image")) {
            m_defaultImageServiceId = profileId;
        } else {
            m_defaultVideoServiceId = profileId;
        }
    }
    QString persistenceError;
    if (!saveProfiles(&persistenceError)) {
        m_defaultTextServiceId = previousTextDefault;
        m_defaultImageServiceId = previousImageDefault;
        m_defaultVideoServiceId = previousVideoDefault;
        setError(persistenceError);
        emit profilesChanged();
        return false;
    }
    setError({});
    emit profilesChanged();
    return true;
}

bool AiSettingsController::saveCredential(const QString& profileId, const QString& secret)
{
    if (indexOfProfile(profileId) < 0 || !m_credentialStore) {
        setError(QStringLiteral("服务配置或系统凭据库不可用。"));
        return false;
    }
    if (secret.trimmed().isEmpty()) {
        setError(QStringLiteral("凭据不能为空；如需移除，请使用删除凭据操作。"));
        return false;
    }

    QString credentialError;
    if (!m_credentialStore->store(profileId, secret, &credentialError)) {
        setError(credentialError);
        return false;
    }
    setError({});
    emit profilesChanged();
    return true;
}

bool AiSettingsController::removeCredential(const QString& profileId)
{
    if (indexOfProfile(profileId) < 0 || !m_credentialStore) {
        setError(QStringLiteral("服务配置或系统凭据库不可用。"));
        return false;
    }
    QString credentialError;
    if (!m_credentialStore->remove(profileId, &credentialError)) {
        setError(credentialError);
        return false;
    }
    setError({});
    emit profilesChanged();
    return true;
}

bool AiSettingsController::hasCredential(const QString& profileId) const
{
    return indexOfProfile(profileId) >= 0 && m_credentialStore
           && m_credentialStore->contains(profileId);
}

bool AiSettingsController::isServiceAuthorized(const QString& profileId) const
{
    const int index = indexOfProfile(profileId);
    if (index < 0) {
        return false;
    }
    const AiServiceProfile profile = AiServiceProfile::fromVariantMap(
        m_profiles.at(index).toMap());
    if (profile.usesLoopbackEndpoint()) {
        return true;
    }

    QSettings settings;
    const QString key = QStringLiteral("ai/authorization/") + profile.id;
    return settings.value(key).toString() == profile.authorizationFingerprint();
}

bool AiSettingsController::authorizeExternalService(const QString& profileId)
{
    const int index = indexOfProfile(profileId);
    if (index < 0) {
        setError(QStringLiteral("找不到要授权的服务配置。"));
        return false;
    }
    const AiServiceProfile profile = AiServiceProfile::fromVariantMap(
        m_profiles.at(index).toMap());
    if (profile.usesLoopbackEndpoint()) {
        setError(QStringLiteral("本机回环服务不需要外部服务授权。"));
        return false;
    }
    QString validationError;
    if (!profile.isValid(&validationError)) {
        setError(validationError);
        return false;
    }

    QSettings settings;
    settings.setValue(QStringLiteral("ai/authorization/") + profile.id,
                      profile.authorizationFingerprint());
    settings.sync();
    if (settings.status() != QSettings::NoError) {
        setError(QStringLiteral("无法保存外部服务授权状态。"));
        return false;
    }
    setError({});
    emit profilesChanged();
    return true;
}

bool AiSettingsController::revokeServiceAuthorization(const QString& profileId)
{
    const int index = indexOfProfile(profileId);
    if (index < 0) {
        setError(QStringLiteral("找不到要撤销授权的服务配置。"));
        return false;
    }
    const AiServiceProfile profile = AiServiceProfile::fromVariantMap(
        m_profiles.at(index).toMap());
    if (profile.usesLoopbackEndpoint()) {
        setError(QStringLiteral("本机回环服务没有外部服务授权。"));
        return false;
    }

    QSettings settings;
    settings.remove(QStringLiteral("ai/authorization/") + profile.id);
    settings.sync();
    if (settings.status() != QSettings::NoError) {
        setError(QStringLiteral("无法撤销外部服务授权状态。"));
        return false;
    }
    setError({});
    emit profilesChanged();
    return true;
}

void AiSettingsController::loadProfiles()
{
    QSettings settings;
    m_defaultTextServiceId = settings.value(QStringLiteral("ai/default/text")).toString();
    m_defaultImageServiceId = settings.value(QStringLiteral("ai/default/image")).toString();
    m_defaultVideoServiceId = settings.value(QStringLiteral("ai/default/video")).toString();

    const int count = settings.beginReadArray(QStringLiteral("ai/services"));
    for (int index = 0; index < count; ++index) {
        settings.setArrayIndex(index);
        AiServiceProfile profile;
        profile.id = settings.value(QStringLiteral("id")).toString();
        profile.name = settings.value(QStringLiteral("name")).toString();
        profile.capability = settings.value(QStringLiteral("capability")).toString();
        profile.protocol = settings.value(QStringLiteral("protocol")).toString();
        profile.endpoint = settings.value(QStringLiteral("endpoint")).toString();
        profile.model = settings.value(QStringLiteral("model")).toString();
        profile.dataHandlingNote = settings.value(QStringLiteral("dataHandlingNote")).toString();
        profile.disclosure = settings.value(QStringLiteral("disclosure")).toMap();
        if (!profile.id.isEmpty()) {
            m_profiles.append(profileValues(profile));
        }
    }
    settings.endArray();
}

bool AiSettingsController::saveProfiles(QString* errorMessage) const
{
    QSettings settings;
    settings.beginWriteArray(QStringLiteral("ai/services"), m_profiles.size());
    for (qsizetype index = 0; index < m_profiles.size(); ++index) {
        settings.setArrayIndex(static_cast<int>(index));
        const AiServiceProfile profile = AiServiceProfile::fromVariantMap(
            m_profiles.at(index).toMap());
        settings.setValue(QStringLiteral("id"), profile.id);
        settings.setValue(QStringLiteral("name"), profile.name);
        settings.setValue(QStringLiteral("capability"), profile.capability);
        settings.setValue(QStringLiteral("protocol"), profile.protocol);
        settings.setValue(QStringLiteral("endpoint"), profile.endpoint);
        settings.setValue(QStringLiteral("model"), profile.model);
        settings.setValue(QStringLiteral("dataHandlingNote"), profile.dataHandlingNote);
        settings.setValue(QStringLiteral("disclosure"), profile.disclosure);
    }
    settings.endArray();
    settings.setValue(QStringLiteral("ai/default/text"), m_defaultTextServiceId);
    settings.setValue(QStringLiteral("ai/default/image"), m_defaultImageServiceId);
    settings.setValue(QStringLiteral("ai/default/video"), m_defaultVideoServiceId);
    settings.sync();
    if (settings.status() != QSettings::NoError) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("无法保存 AI 服务配置，请检查应用设置目录权限。");
        }
        return false;
    }
    return true;
}

void AiSettingsController::setError(const QString& message)
{
    if (m_errorMessage == message) {
        return;
    }
    m_errorMessage = message;
    emit errorMessageChanged();
}

int AiSettingsController::indexOfProfile(const QString& profileId) const
{
    for (qsizetype index = 0; index < m_profiles.size(); ++index) {
        if (m_profiles.at(index).toMap().value(QStringLiteral("id")).toString() == profileId) {
            return static_cast<int>(index);
        }
    }
    return -1;
}

} // namespace sceneforge::ai
