#pragma once

#include "projectdraft.h"

namespace sceneforge::project {
// 保守抽取可核对的文字依据，不判断事实或自动创建设定关联。
QVariantMap suggestSceneBreakdown(const QList<ScriptBlockDraft>& blocks,
                                  const QList<BibleItemDraft>& bible);
} // 命名空间 sceneforge::project
