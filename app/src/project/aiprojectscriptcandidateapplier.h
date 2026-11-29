#pragma once

#include "projectdraft.h"

#include <QString>

namespace sceneforge::project {

// 全剧候选经身份校验后按集保存为独立版本，不改写正式剧本。
class AiProjectScriptCandidateApplier final {
public:
    static bool apply(ProjectDraft& draft,
                      const AiGenerationTaskDraft& task,
                      QString* errorMessage);
};

} // 命名空间 sceneforge::project
