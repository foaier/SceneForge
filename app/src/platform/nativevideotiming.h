#pragma once
#include <QString>
#include <atomic>

namespace sceneforge::platform {
struct NativeVideoTiming {
    bool success = false;
    bool cancelled = false;
    QString error;
    int width = 0;
    int height = 0;
    int frameCount = 0;
    int gapCount = 0;
    int interlacedFrames = 0;
    int unknownScanFrames = 0;
    qint64 firstTicks = 0;
    qint64 endTicks = 0;
};
// 完整读取唯一视频流的解码样本；时间单位为 100 纳秒，不以容器总时长代替画面范围。
NativeVideoTiming readNativeVideoTiming(const QString& path, const std::atomic_bool& cancelled);
} // 命名空间 sceneforge::platform
