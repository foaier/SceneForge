#pragma once

#include "projectdraft.h"

#include <QList>

namespace sceneforge::project {

class StoryImpactAnalyzer final {
public:
    static QList<StoryImpactDraft> analyzeBibleChanges(const ProjectDraft& previous,
                                                       const ProjectDraft& current);
};

} // 命名空间 sceneforge::project
