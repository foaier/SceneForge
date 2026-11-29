#pragma once

#include "projectdraft.h"

#include <QString>
#include <QStringList>

namespace sceneforge::project {

// 校验批量改写目标快照并一次性替换全部目标段落的正文。
class AiBatchScriptCandidateApplier final {
public:
    static bool apply(ProjectDraft& draft,
                      const AiGenerationTaskDraft& task,
                      QStringList* affectedEpisodeIds,
                      QString* errorMessage);
};

} // 命名空间 sceneforge::project
