#pragma once
#include "projectdraft.h"

namespace sceneforge::project {
// 仅构造按分镜计划编排的试听清单，不推断实际视频或剪辑时间线。
QVariantMap soundMixPlan(const ProjectDraft& draft, const QString& episodeId, const QString& language,
                        const QString& sceneId, const QString& shotId);
}
