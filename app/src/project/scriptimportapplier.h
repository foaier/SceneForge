#pragma once

#include "projectdraft.h"
#include "../documents/documentimport.h"

namespace sceneforge::project {

QString importTargetFingerprint(const EpisodeDraft& episode);
bool applyScriptImport(ProjectDraft* draft, const documents::ScriptImport& input,
                       const QString& relativeSourcePath, QString* error);

} // 命名空间 sceneforge::project
