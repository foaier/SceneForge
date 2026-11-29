#pragma once

#include "projectdraft.h"

#include <QVariantMap>

namespace sceneforge::project {

// 提供可解释的剧本时长估算与规则型质量提示。
class QualityAnalyzer final {
public:
    static QVariantMap analyze(const ProjectDraft& project,
                               const QVariantMap& reviewedFindingStatuses);
};

} // namespace sceneforge::project
