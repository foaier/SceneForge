#include "screensession.h"
#include "proxycatalog.h"
#include "../../src/platform/pcmaudiostream.h"
#include <QElapsedTimer>
#include <QThread>
#include <algorithm>

namespace sceneforge::probe {

ScreenSession::ScreenSession(const PlaybackLayout &layout, int startFrame, bool paused) : paused_(paused)
{
    worker_ = std::thread([this, layout, startFrame] { run(layout, startFrame); });
}

ScreenSession::~ScreenSession()
{
    cancel();
    if (worker_.joinable()) worker_.join();
}

ScreenSnapshot ScreenSession::snapshot(bool consume)
{
    std::lock_guard lock(mutex_);
    if (consume) consumed_ = state_.revision;
    return state_;
}

void ScreenSession::run(const PlaybackLayout &layout, int startFrame)
{
    platform::PcmStreamResult result;
    try {
        DeviceProbeAudio audio(layout, startFrame);
        ScreenFrameQueue video(layout, startFrame, cancelled_);
        require(video.waitReady(), "video prebuffer failed: " + video.statistics().error.toStdString());
        const FrameSampleClock clock(layout.rate, 1001, 48000);
        const auto first = clock.sampleBoundary(startFrame);
        const auto total = clock.sampleBoundary(layout.end) - first;
        media::WaveAudioInfo format;
        format.channels = 2;
        format.sampleRate = 48000;
        format.bitsPerSample = 32;
        format.frameBytes = 8;
        format.floatingPoint = true;
        int lastFrame = -1;
        qint64 lastPlayed = -1;
        int frozenCallbacks = 0;
        const auto read = [&](char *bytes, qint64 size) {
            const auto count = audio.read(bytes, size);
            // 本项读取真实双轨混音后静音；数值正确性由独立 device_playback 项逐采样检查。
            if (count == size) std::fill_n(bytes, size, char{});
            return count;
        };
        const auto present = [&](qint64 played) {
            const auto absolute = first + std::min(played, total - 1);
            const int frame = static_cast<int>(clock.frameContainingSample(absolute));
            QueuedPicture decoded;
            if (frame != lastFrame) {
                decoded = video.take(frame);
            }
            const auto queue = video.statistics();
            require(queue.error.isEmpty(), "screen decoder failed: " + queue.error.toStdString());
            // 连续两个稳定回调后才表示设备已暂停，不能把用户请求直接当成设备确认。
            frozenCallbacks = paused_.load() && played == lastPlayed ? frozenCallbacks + 1 : 0;
            lastPlayed = played;
            std::lock_guard lock(mutex_);
            if (cancelled_.load()) return false;
            state_.played = played;
            state_.queue = queue;
            if (!decoded.image.isNull() && decoded.frame > lastFrame) {
                state_.skippedFrames += std::max(0, decoded.frame - (lastFrame < 0 ? startFrame - 1 : lastFrame) - 1);
                state_.maximumPublishedLagFrames = std::max(state_.maximumPublishedLagFrames, frame - decoded.frame);
                if (state_.revision != consumed_) ++state_.overwritten;
                state_.image = std::move(decoded.image);
                state_.frame = decoded.frame;
                ++state_.revision;
                lastFrame = decoded.frame;
            }
            // 解码落后时，暂停确认须同时等待对应画面，避免显示“已暂停”后又跳动一帧。
            state_.paused = frozenCallbacks >= 2 && lastFrame == frame;
            return true;
        };
        result = platform::streamPcmAudio(format, total, read, cancelled_, {}, present, &paused_, 4);
        if (result.success) {
            {
                std::lock_guard lock(mutex_);
                state_.lastFrameAtAudioEnd = lastFrame;
                state_.publishedBeforeAudioEnd = state_.revision;
            }
            // 设备已释放后允许有限等待末帧；不阻塞设备回调，也不把补齐末帧算作实时交付。
            QElapsedTimer tail;
            tail.start();
            while (lastFrame != layout.end - 1 && !cancelled_.load() && tail.elapsed() < 1500) {
                if (!present(total)) break;
                if (lastFrame != layout.end - 1) QThread::msleep(2);
            }
            {
                std::lock_guard lock(mutex_);
                state_.completionFrameWaitMilliseconds = tail.elapsed();
            }
            if (cancelled_.load()) { result.success = false; result.cancelled = true; }
            else if (lastFrame != layout.end - 1) {
                result.success = false;
                result.error = QStringLiteral("声音已结束，但最后画面未能在限定时间内解码");
            }
        }
        if (!audio.error().isEmpty()) result.error += audio.error();
        if (result.success && layout.proxyCatalog)
            layout.proxyCatalog->verify(layout.sourceSet == VideoSourceSet::QuadProxy, &cancelled_);
    } catch (const std::exception &error) {
        result.success = false;
        result.error = QString::fromUtf8(error.what());
    }
    std::lock_guard lock(mutex_);
    state_.finished = true;
    state_.success = result.success;
    state_.cancelled = cancelled_.load() || result.cancelled;
    // 请求取消后的呈现拒绝属于正常结束；真正的设备清理失败始终上报。
    if (result.cleanupFailed || (!result.success && !state_.cancelled)) state_.error = result.error;
}

} // 命名空间 sceneforge::probe
