#pragma once
#include "nativevideotiming.h"
#include <QImage>
#include <functional>

namespace sceneforge::platform {
// 只提交与选区相交的真实画面；时间相对于第一解码帧，单位为 100 纳秒。
using NativeVideoFrameConsumer = std::function<bool(const QImage&, qint64, qint64)>;
NativeVideoTiming readNativeVideoFrames(const QString& path, qint64 firstTicks, qint64 endTicks,
    const std::atomic_bool& cancelled, const NativeVideoFrameConsumer& consumer,
    const std::function<void()>& progress = {});
} // 命名空间 sceneforge::platform
