#include "pcmaudiostream.h"
#include "pcmaudiodeviceguard.h"
#include "../media/pcmsample.h"
#include <QElapsedTimer>
#include <array>
#include <algorithm>
#include <memory>

#ifdef Q_OS_WIN
#include <windows.h>
#include <mmsystem.h>
#endif

namespace sceneforge::platform {
PcmStreamResult streamPcmAudio(const media::WaveAudioInfo& format, qint64 totalFrames,
    const std::function<qint64(char*, qint64)>& reader, const std::atomic_bool& cancelled,
    const std::function<void()>& started, const std::function<bool(qint64)>& position,
    const std::atomic_bool* paused, int positionPollMilliseconds, const std::function<bool()>& interruptRequested)
{
    PcmStreamResult result;
    if (cancelled.load()) { result.cancelled = true; return result; }
    if (pcmDeviceCleanupFailed.load()) {
        result.cleanupFailed = true; result.error = QStringLiteral("上次音频设备清理失败，请保存作品并重启应用后再试听。"); return result;
    }
    if (!reader || !media::supportedPcmFormat(format) || positionPollMilliseconds < 1 || positionPollMilliseconds > 20
        || totalFrames <= 0 || totalFrames > 2LL * 1024 * 1024 * 1024 / format.frameBytes) {
        result.error = QStringLiteral("流式试听的 PCM 参数或范围无效。"); return result;
    }
#ifdef Q_OS_WIN
    const auto outputFormat = media::devicePcmFormat(format);
    media::PcmConversionStats conversionStats;
    struct Buffer { WAVEHDR header{}; QByteArray bytes; bool prepared = false; bool submitted = false; };
    struct State { HWAVEOUT device = nullptr; HANDLE event = nullptr; std::array<Buffer, 4> buffers; };
    auto state = std::make_unique<State>();
    state->event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!state->event) { result.error = QStringLiteral("无法创建音频设备通知事件。"); return result; }
    const auto deviceError = [&](MMRESULT code) { result.error = QStringLiteral("流式音频设备失败（错误码 %1）。").arg(code); };
    const auto cleanup = [&] {
        MMRESULT code = MMSYSERR_NOERROR;
        if (state->device) {
            code = waveOutReset(state->device);
            if (code == MMSYSERR_NOERROR) {
                for (auto& buffer : state->buffers) if (buffer.prepared) {
                    const auto unprepare = waveOutUnprepareHeader(state->device, &buffer.header, sizeof(WAVEHDR));
                    if (unprepare != MMSYSERR_NOERROR) code = unprepare;
                    else buffer.prepared = false;
                }
                if (code == MMSYSERR_NOERROR) code = waveOutClose(state->device);
            }
        }
        if (code != MMSYSERR_NOERROR) {
            result.success = false;
            result.cleanupFailed = true;
            pcmDeviceCleanupFailed.store(true);
            result.error += QStringLiteral(" 音频设备未归还缓冲区（错误码 %1）；保留缓冲区至进程结束。").arg(code);
            // 异常驱动仍持有地址时不能释放内存和通知句柄。
            (void)state.release();
        } else CloseHandle(state->event);
    };
    WAVEFORMATEX native{};
    native.wFormatTag = WAVE_FORMAT_PCM; native.nChannels = static_cast<WORD>(format.channels);
    native.nSamplesPerSec = static_cast<DWORD>(format.sampleRate); native.wBitsPerSample = static_cast<WORD>(outputFormat.bitsPerSample);
    native.nBlockAlign = static_cast<WORD>(outputFormat.frameBytes); native.nAvgBytesPerSec = native.nSamplesPerSec * native.nBlockAlign;
    auto code = waveOutOpen(&state->device, WAVE_MAPPER, &native, reinterpret_cast<DWORD_PTR>(state->event), 0, CALLBACK_EVENT);
    if (code != MMSYSERR_NOERROR) { deviceError(code); cleanup(); return result; }
    // 先预填四个 200 毫秒块再启动设备，循环复用已归还的缓冲区。
    code = waveOutPause(state->device);
    if (code != MMSYSERR_NOERROR) { deviceError(code); cleanup(); return result; }
    const qint64 blockBytes = qint64(format.sampleRate / 5) * format.frameBytes;
    qint64 remaining = totalFrames * format.frameBytes;
    bool playing = false;
    bool devicePaused = true;
    QElapsedTimer progress; progress.start();
    while (remaining > 0 || std::any_of(state->buffers.cbegin(), state->buffers.cend(), [](const auto& b) { return b.submitted; })) {
        if (cancelled.load()) { result.cancelled = true; cleanup(); return result; }
        // 定位只中断本次设备播放，清空已排队的旧声音；与用户取消整个任务分别报告。
        try {
            if (interruptRequested && interruptRequested()) { result.interrupted = true; cleanup(); return result; }
        } catch (...) { result.error = QStringLiteral("播放定位通知发生异常，试听已停止。"); cleanup(); return result; }
        const bool shouldPause = paused && paused->load();
        if (playing && shouldPause != devicePaused) {
            code = shouldPause ? waveOutPause(state->device) : waveOutRestart(state->device);
            if (code != MMSYSERR_NOERROR) { deviceError(code); cleanup(); return result; }
            devicePaused = shouldPause;
            progress.restart();
        }
        for (auto& buffer : state->buffers) {
            if (playing && devicePaused) break;
            if (buffer.submitted) {
                if (!(buffer.header.dwFlags & WHDR_DONE)) continue;
                buffer.submitted = false; progress.restart();
            }
            if (!remaining) continue;
            if (buffer.prepared) {
                code = waveOutUnprepareHeader(state->device, &buffer.header, sizeof(WAVEHDR));
                if (code != MMSYSERR_NOERROR) { deviceError(code); cleanup(); return result; }
                buffer.prepared = false;
            }
            const auto size = std::min(blockBytes, remaining); buffer.bytes.resize(size);
            qint64 received = 0;
            try { received = reader(buffer.bytes.data(), size); }
            catch (...) { result.error = QStringLiteral("音频读取器发生异常，试听已停止。"); cleanup(); return result; }
            if (received != size) {
                result.cancelled = cancelled.load(); result.error = QStringLiteral("流式音频片段读取不完整，试听已停止。"); cleanup(); return result;
            }
            if (cancelled.load()) { result.cancelled = true; cleanup(); return result; }
            QByteArray converted;
            if (!media::convertDevicePcm(buffer.bytes, format, &converted, &conversionStats, &result.error, &cancelled)) {
                result.cancelled = cancelled.load(); cleanup(); return result;
            }
            buffer.bytes = std::move(converted); result.warning = media::pcmConversionWarning(format, conversionStats);
            buffer.header = {}; buffer.header.lpData = buffer.bytes.data(); buffer.header.dwBufferLength = static_cast<DWORD>(buffer.bytes.size());
            code = waveOutPrepareHeader(state->device, &buffer.header, sizeof(WAVEHDR));
            if (code != MMSYSERR_NOERROR) { deviceError(code); cleanup(); return result; }
            buffer.prepared = true;
            code = waveOutWrite(state->device, &buffer.header, sizeof(WAVEHDR));
            if (code != MMSYSERR_NOERROR) { deviceError(code); cleanup(); return result; }
            buffer.submitted = true; remaining -= size; result.submittedBytes += buffer.bytes.size();
        }
        qint64 buffered = 0;
        for (const auto& buffer : state->buffers) buffered += buffer.bytes.size();
        result.maximumBufferedBytes = std::max(result.maximumBufferedBytes, buffered);
        if (!playing) {
            if (!shouldPause) {
                code = waveOutRestart(state->device);
                if (code != MMSYSERR_NOERROR) { deviceError(code); cleanup(); return result; }
                devicePaused = false;
            }
            playing = true; progress.restart();
            try { if (started) started(); }
            catch (...) { result.error = QStringLiteral("音频状态通知发生异常，试听已停止。"); cleanup(); return result; }
        }
        if (devicePaused) progress.restart(); // 主动暂停不触发十秒设备停滞判定。
        if (progress.elapsed() > 10000) { result.error = QStringLiteral("音频设备连续十秒未归还缓冲区，试听已停止。"); cleanup(); return result; }
        if (position) {
            // 使用设备已播放的采样位置驱动画面，不把已提交缓冲或墙上时钟当作已发声。
            MMTIME time{}; time.wType = TIME_SAMPLES;
            code = waveOutGetPosition(state->device, &time, sizeof(time));
            if (code != MMSYSERR_NOERROR) { deviceError(code); cleanup(); return result; }
            qint64 frames = 0;
            if (time.wType == TIME_SAMPLES) frames = time.u.sample;
            else if (time.wType == TIME_BYTES) frames = time.u.cb / outputFormat.frameBytes;
            else if (time.wType == TIME_MS) frames = qint64(time.u.ms) * format.sampleRate / 1000;
            else { result.error = QStringLiteral("音频设备未提供可用的播放时钟，无法同步预览。"); cleanup(); return result; }
            if (frames < result.playedFrames || frames > totalFrames) {
                result.error = QStringLiteral("音频设备播放时钟回退或超出片段，预览已停止。"); cleanup(); return result;
            }
            result.playedFrames = frames;
            try { if (!position(frames)) { result.error = QStringLiteral("画面呈现失败，音画预览已停止。"); cleanup(); return result; } }
            catch (...) { result.error = QStringLiteral("画面状态通知发生异常，预览已停止。"); cleanup(); return result; }
        }
        // 较短查询间隔用于高帧率预览；读取/转换仍可能耗时，不把间隔冒充回调时限。
        if (WaitForSingleObject(state->event, static_cast<DWORD>(positionPollMilliseconds)) == WAIT_FAILED) {
            result.error = QStringLiteral("等待音频设备时失败。"); cleanup(); return result;
        }
    }
    result.success = !cancelled.load(); result.cancelled = cancelled.load(); cleanup();
#else
    Q_UNUSED(started)
    Q_UNUSED(position)
    Q_UNUSED(paused)
    Q_UNUSED(interruptRequested)
    result.error = QStringLiteral("当前系统尚未配置流式 PCM 试听后端。");
#endif
    return result;
}
}
