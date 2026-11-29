#pragma once

#include "../ai/aicredentialstore.h"

namespace sceneforge::platform {

class WindowsCredentialStore final : public ai::AiCredentialStore {
public:
    bool store(const QString& profileId,
               const QString& secret,
               QString* errorMessage) override;
    bool retrieve(const QString& profileId,
                  QString* secret,
                  QString* errorMessage) const override;
    bool remove(const QString& profileId, QString* errorMessage) override;
    bool contains(const QString& profileId) const override;

private:
    static QString targetName(const QString& profileId);
};

} // namespace sceneforge::platform
