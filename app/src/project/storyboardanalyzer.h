#pragma once

#include "projectdraft.h"

namespace sceneforge::project {

// 只读统计已填写的镜头计划；不推断语义、不改写镜头或剧本。
class StoryboardAnalyzer final {
public:
    static QVariantMap analyze(const ProjectDraft& project, const QVariantMap& reviewedStatuses,
                               const QString& scopeType = QStringLiteral("project"),
                               const QString& targetId = {});
};

} // 命名空间 sceneforge::project
