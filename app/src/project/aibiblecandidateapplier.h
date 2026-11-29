#pragma once

#include "projectdraft.h"

#include <QJsonArray>
#include <QString>

namespace sceneforge::project {

class AiBibleCandidateApplier final {
public:
    static bool apply(ProjectDraft& draft,
                      const QString& targetType,
                      const QString& targetId,
                      const QJsonArray& candidates,
                      QString* errorMessage);
};

} // namespace sceneforge::project
