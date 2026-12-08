#pragma once
#include "sequencemediasession.h"
#include "sequencepreviewplan.h"
#include <QVariantMap>

namespace sceneforge::media {
// 对本次已核验来源、版本和预览区间形成限制确认依据，不持久化通用放行标记。
QVariantMap sequenceCompatibilityReview(const SequenceMediaSession& session, const SequencePreviewPlan& plan);
} // 命名空间 sceneforge::media
