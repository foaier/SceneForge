#pragma once

#include <QString>

namespace sceneforge::ai {

class AiCredentialStore {
public:
    virtual ~AiCredentialStore() = default;

    virtual bool store(const QString& profileId,
                       const QString& secret,
                       QString* errorMessage) = 0;
    virtual bool retrieve(const QString& profileId,
                          QString* secret,
                          QString* errorMessage) const = 0;
    virtual bool remove(const QString& profileId, QString* errorMessage) = 0;
    virtual bool contains(const QString& profileId) const = 0;
};

} // namespace sceneforge::ai
