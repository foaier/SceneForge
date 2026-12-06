#pragma once

#include "aivideogenerationcontract.h"

namespace sceneforge::ai {

// 将确认后的结构化要求和已选资料转换成可检查的中文生成摘要。
QString buildAiVideoRequestSummary(const AiVideoGenerationRequest& request);
QString buildAiVideoContextSummary(const QVariantList& sources);

} // namespace sceneforge::ai
