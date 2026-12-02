#pragma once
#include "projectdraft.h"
#include <QHash>
#include <QSqlDatabase>

namespace sceneforge::project {
// 移场、分集或合并后只更新定位；原始证据、复核状态与理由保持不变。
bool relocateStoryImpacts(QSqlDatabase& database, const ProjectDraft& draft,
                         const QHash<QString, QString>& mergedTargets, QString* error);
}
