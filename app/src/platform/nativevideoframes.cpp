#include "nativevideoreader.h"

namespace sceneforge::platform {
NativeVideoTiming readNativeVideoFrames(const QString& path, qint64 firstTicks, qint64 endTicks,
    const std::atomic_bool& cancelled, const NativeVideoFrameConsumer& consumer, const std::function<void()>& progress)
{
    if (!consumer || firstTicks < 0 || endTicks <= firstTicks || endTicks > 24LL * 60 * 60 * 10000000) {
        NativeVideoTiming result; result.error = QStringLiteral("共同预览的画面区间或接收器无效。"); return result;
    }
    return readNativeVideo(path, cancelled, firstTicks, endTicks, consumer, progress);
}
}
