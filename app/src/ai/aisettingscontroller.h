#pragma once

#include "aicredentialstore.h"

#include <QObject>
#include <QVariantList>

namespace sceneforge::ai {

class AiSettingsController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList profiles READ profiles NOTIFY profilesChanged)
    Q_PROPERTY(QString defaultTextServiceId READ defaultTextServiceId NOTIFY profilesChanged)
    Q_PROPERTY(QString defaultImageServiceId READ defaultImageServiceId NOTIFY profilesChanged)
    Q_PROPERTY(QString defaultVideoServiceId READ defaultVideoServiceId NOTIFY profilesChanged)
    Q_PROPERTY(QString lastProfileId READ lastProfileId NOTIFY profilesChanged)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY errorMessageChanged)

public:
    explicit AiSettingsController(AiCredentialStore* credentialStore,
                                  QObject* parent = nullptr);

    QVariantList profiles() const;
    QString defaultTextServiceId() const;
    QString defaultImageServiceId() const;
    QString defaultVideoServiceId() const;
    QString lastProfileId() const;
    QString errorMessage() const;

    Q_INVOKABLE QString upsertProfile(const QVariantMap& values);
    Q_INVOKABLE bool removeProfile(const QString& profileId);
    Q_INVOKABLE bool setDefaultService(const QString& capability,
                                       const QString& profileId);
    Q_INVOKABLE bool saveCredential(const QString& profileId, const QString& secret);
    Q_INVOKABLE bool removeCredential(const QString& profileId);
    Q_INVOKABLE bool hasCredential(const QString& profileId) const;
    Q_INVOKABLE bool isServiceAuthorized(const QString& profileId) const;
    Q_INVOKABLE bool authorizeExternalService(const QString& profileId);
    Q_INVOKABLE bool revokeServiceAuthorization(const QString& profileId);

signals:
    void profilesChanged();
    void errorMessageChanged();

private:
    void loadProfiles();
    bool saveProfiles(QString* errorMessage) const;
    void setError(const QString& message);
    int indexOfProfile(const QString& profileId) const;

    AiCredentialStore* m_credentialStore = nullptr;
    QVariantList m_profiles;
    QString m_defaultTextServiceId;
    QString m_defaultImageServiceId;
    QString m_defaultVideoServiceId;
    QString m_lastProfileId;
    QString m_errorMessage;
};

} // namespace sceneforge::ai
