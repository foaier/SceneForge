#pragma once

#include "projectdraft.h"

#include <QVariantList>

namespace sceneforge::project {

// 依据显式设定关联、结构化场次字段和相邻镜头文字生成只读连续性提示。
class ContinuityAnalyzer final {
public:
    static QVariantList analyzeEpisode(const ProjectDraft& project,
                                       const EpisodeDraft& episode,
                                       const QVariantMap& reviewedStatuses,
                                       const QString& scopeType,
                                       const QString& targetId);
};

} // namespace sceneforge::project
