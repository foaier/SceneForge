#pragma once
#include "sequencemotionrequest.h"
#include <atomic>
#include <memory>

namespace sceneforge::media {
// 原件由既有画面图逐帧解码，内存只保留算法状态与有界结果，不生成整段 RGBA 缓存。
bool analyzeSequenceMotion(const SequenceMotionRequest& request, std::shared_ptr<std::atomic_bool> cancelled,
    SequenceMotionResult* output, QString* error);
}
