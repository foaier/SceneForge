#pragma once
#include "projectdraft.h"

namespace sceneforge::project {
// 只读解析当前作品中可由稳定身份证明的关系；缺失来源不按名称猜测或自动替换。
QVariantMap sequenceContentOrigins(const ProjectDraft& draft, const EditSequenceDraft& sequence, const QString& contentId);
} // 命名空间 sceneforge::project
