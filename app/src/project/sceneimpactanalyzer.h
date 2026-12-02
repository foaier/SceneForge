#pragma once

#include "projectdraft.h"

namespace sceneforge::project {

QList<StoryImpactDraft> sceneBreakdownImpacts(const ProjectDraft& previous, const ProjectDraft& current);

} // 命名空间 sceneforge::project
