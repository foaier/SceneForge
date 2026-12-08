#pragma once
#include "../media/waveaudio.h"
#include <atomic>
#include <functional>

namespace sceneforge::platform {
struct PcmStreamResult {
    bool success = false;
    bool cancelled = false;
    bool interrupted = false;
    bool cleanupFailed = false;
    QString error;
    QString warning;
    qint64 submittedBytes = 0;
    qint64 maximumBufferedBytes = 0;
    qint64 playedFrames = 0;
};
// 在工作线程执行。读取器必须精确返回请求字节数；状态回调同样来自工作线程。
// 可选暂停标记只暂停设备及后续填充，保留已排队缓冲；取消在暂停中仍有效。
// 查询间隔为 1–20 毫秒，只控制事件等待上限，不保证操作系统调度或设备位置精度。
PcmStreamResult streamPcmAudio(const media::WaveAudioInfo& format, qint64 totalFrames,
    const std::function<qint64(char*, qint64)>& reader, const std::atomic_bool& cancelled,
    const std::function<void()>& started = {},
    const std::function<bool(qint64)>& position = {}, const std::atomic_bool* paused = nullptr,
    int positionPollMilliseconds = 20, const std::function<bool()>& interruptRequested = {});
}
