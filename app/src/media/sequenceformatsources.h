#pragma once
#include "sequencemediaprobe.h"
#include "../project/editsequenceformat.h"
#include <QVariantList>

namespace sceneforge::media {
// 只使用本次已核验的媒体流；未知显示比例明确保留为未知，不猜测为方形像素。
bool describeSequenceFormatSources(const project::SequenceInputPlan& plan, const SequenceDecodedMedia& decoded,
    const project::SequenceFormat& target, QVariantList* rows, QString* error);
bool describeSequenceImageSources(const SequenceAssetSnapshot& snapshot, const project::SequenceFormat& target,
    const std::atomic_bool& cancelled, QVariantList* rows, QString* error);
} // 命名空间 sceneforge::media
