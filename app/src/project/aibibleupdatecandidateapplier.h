#pragma once

#include "projectdraft.h"

#include <QJsonArray>
#include <QString>

namespace sceneforge::project {

// 校验并应用用户确认的既有创作圣经修改候选。
class AiBibleUpdateCandidateApplier final {
public:
    static QString fingerprint(const BibleItemDraft& item);
    static bool apply(ProjectDraft& draft,
                      const QString& targetItemId,
                      const QString& expectedFingerprint,
                      const QJsonArray& candidates,
                      QString* errorMessage);
};

} // namespace sceneforge::project
