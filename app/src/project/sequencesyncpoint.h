#pragma once
#include "editsequence.h"
#include "sequencesyncgroup.h"
#include <optional>

namespace sceneforge::project {
// 来源键只证明登记的内容身份；原文件可用性由实际媒体核验单独确认。
std::optional<SequenceSyncMember> captureSequenceSyncPoint(const EditSequenceDraft& sequence, const QString& contentId);
bool sequenceSyncTimeRemapped(const EditSequenceDraft& sequence, const QString& contentId);
}
