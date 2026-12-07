#pragma once
#include "sequencerendersnapshot.h"
#include "sequencedisplaytransform.h"

namespace sceneforge::media {
// 探测成功不等于显示支持；未知色彩、旋转、裁边和隔行来源必须明确拒绝。
bool sequenceVideoDisplayInput(const DecodedStreamProbe& probe, SequenceDisplayInput* output, QString* error);
} // 命名空间 sceneforge::media
