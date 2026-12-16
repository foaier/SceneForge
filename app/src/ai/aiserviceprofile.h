#pragma once

#include <QString>
#include <QVariantMap>

namespace sceneforge::ai {

struct AiServiceProfile {
    QString id;
    QString name;
    QString capability;
    QString protocol;
    QString endpoint;
    QString model;
    QString dataHandlingNote;
    QVariantMap disclosure;

    bool isValid(QString* errorMessage = nullptr) const;
    bool usesLoopbackEndpoint() const;
    QString authorizationFingerprint() const;
    QString disclosureState() const;
    QString disclosureSummary() const;
    QVariantMap toVariantMap(bool hasCredential) const;
    static AiServiceProfile fromVariantMap(const QVariantMap& values);
};

} // namespace sceneforge::ai
