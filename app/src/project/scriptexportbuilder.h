#pragma once

#include "projectdraft.h"

namespace sceneforge::project {

QString exportVersionLabel(const QString& type, const QString& status, const QString& language);
QVariantMap buildScriptExport(const ProjectDraft& draft, const QString& title,
                             const QVariantMap& options, QString* error);

} // 命名空间 sceneforge::project
