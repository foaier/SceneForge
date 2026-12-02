#pragma once

#include "projectdraft.h"

namespace sceneforge::project {

// 只比较现存场次所关联的正文、类型和场内顺序，不把状态确认当作剧本改写。
QList<StoryImpactDraft> sceneScriptChangeImpacts(const ProjectDraft& previous, const ProjectDraft& current);

} // 命名空间 sceneforge::project
