#pragma once
#include <atomic>

namespace sceneforge::platform {
// 驱动未归还内存时禁止进程内任何播放器重新占用设备，需重启应用恢复。
inline std::atomic_bool pcmDeviceCleanupFailed{false};
}
