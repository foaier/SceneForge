#pragma once
#include "../media/waveaudio.h"
#include <atomic>
#include <functional>

namespace sceneforge::platform {
struct NativeAudioDecodeResult {
    bool success = false;
    bool cancelled = false;
    QString error;
    media::WaveAudioInfo format;
};

// 工作线程中的本地文件解码：输出独立 PCM WAV，绝不覆盖已有文件。
// 取消在系统解码调用之间检查；不承诺中断正在执行的系统调用。
NativeAudioDecodeResult decodeNativeAudio(const QString& source, const QString& destination,
    const std::atomic_bool& cancelled, const std::function<void(qint64)>& progress = {});
}
