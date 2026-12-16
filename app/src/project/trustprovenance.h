#pragma once
#include "projectdraft.h"
#include "projectinfo.h"
#include <QSqlDatabase>
namespace sceneforge::project {
bool recordTrustGeneration(const QSqlDatabase& db, const ProjectInfo& info, const ProjectDraft& before,
                           const ProjectDraft& after, QString* error);
}
