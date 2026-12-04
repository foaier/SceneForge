#pragma once

#include "projectdraft.h"

namespace sceneforge::project {

// 为内容影响记录补充镜头关联的媒体素材复核线索，不修改素材本身。
void appendLinkedMediaReviewContext(StoryImpactDraft* impact,
                                    const ShotDraft& shot,
                                    const ProjectDraft& project);

} // namespace sceneforge::project
