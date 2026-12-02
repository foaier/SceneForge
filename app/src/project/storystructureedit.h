#pragma once

#include "projectdraft.h"

namespace sceneforge::project {

// 仅在候选副本中重组内容；调用者负责展示范围、核对版本并原子保存。
bool editStoryStructure(ProjectDraft* draft, const QString& operation,
                        const QString& episodeId, const QString& targetId,
                        const QString& boundaryId, QString* summary, QString* error);

} // 命名空间 sceneforge::project
