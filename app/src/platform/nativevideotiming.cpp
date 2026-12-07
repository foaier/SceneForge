#include "nativevideoreader.h"

namespace sceneforge::platform {
NativeVideoTiming readNativeVideoTiming(const QString& path, const std::atomic_bool& cancelled)
{
    return readNativeVideo(path, cancelled);
}
} // 命名空间 sceneforge::platform
