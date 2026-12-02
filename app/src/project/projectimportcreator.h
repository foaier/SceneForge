#pragma once

#include "../documents/documentimport.h"

namespace sceneforge::project {

bool createImportedProject(const QString& library, const documents::ScriptImport& input,
                           QString* projectPath, QString* error);

} // 命名空间 sceneforge::project
