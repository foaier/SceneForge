#pragma once

#include "projectdraft.h"

namespace sceneforge::project {

bool isSceneBibleType(const QString& type);
bool validateSceneBibleReferences(const QStringList& ids, const QList<BibleItemDraft>& items, QString* error);
QList<StoryImpactDraft> sceneBibleChangeImpacts(const ProjectDraft& previous, const ProjectDraft& current,
    const BibleItemDraft& source, const BibleItemDraft* replacement, const QString& summary);

} // 命名空间 sceneforge::project
