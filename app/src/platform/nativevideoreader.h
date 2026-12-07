#pragma once
#include "nativevideoframes.h"

namespace sceneforge::platform {
// 共享轨道、时序和解码边界；没有画面消费者时仅解码 NV12 并读取时间。
NativeVideoTiming readNativeVideo(const QString& path, const std::atomic_bool& cancelled,
    qint64 firstTicks = 0, qint64 endTicks = 0, const NativeVideoFrameConsumer& consumer = {},
    const std::function<void()>& progress = {});
}
