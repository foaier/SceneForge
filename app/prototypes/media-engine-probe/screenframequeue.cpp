#include "screenframequeue.h"
#include "quadprobevideo.h"
#include <algorithm>
#include <chrono>

namespace sceneforge::probe {

ScreenFrameQueue::ScreenFrameQueue(const PlaybackLayout &layout, int startFrame,
                                 const std::atomic_bool &cancelled)
    : cancelled_(cancelled), startFrame_(startFrame), endFrame_(layout.end), desired_(startFrame)
{
    require(startFrame >= 0 && startFrame < layout.end, "screen queue start out of range");
    worker_ = std::jthread([this, layout, startFrame](std::stop_token stop) { decode(layout, startFrame, stop); });
}

ScreenFrameQueue::~ScreenFrameQueue()
{
    worker_.request_stop();
    changed_.notify_all();
    if (worker_.joinable()) worker_.join();
}

bool ScreenFrameQueue::waitReady()
{
    std::unique_lock lock(mutex_);
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (!ready_ && statistics_.error.isEmpty() && !cancelled_.load()) {
        if (std::chrono::steady_clock::now() >= until) {
            statistics_.error = QStringLiteral("原型画面预备超时");
            return false;
        }
        changed_.wait_for(lock, std::chrono::milliseconds(20));
    }
    return ready_ && statistics_.error.isEmpty() && !cancelled_.load();
}

QueuedPicture ScreenFrameQueue::take(int frame)
{
    require(frame >= startFrame_ && frame < endFrame_, "screen queue requested a frame out of range");
    std::lock_guard lock(mutex_);
    desired_ = std::max(desired_, frame);
    // 解码落后时仍呈现最近的已解码画面，同时返回真实帧号；不能把旧图冒充目标时刻。
    while (frames_.size() > 1 && frames_[1].frame <= frame) frames_.pop_front();
    changed_.notify_all();
    if (frames_.empty() || frames_.front().frame != frame) ++statistics_.misses;
    if (!frames_.empty() && frames_.front().frame <= frame) return frames_.front();
    return {};
}

FrameQueueStats ScreenFrameQueue::statistics()
{
    std::lock_guard lock(mutex_);
    return statistics_;
}

void ScreenFrameQueue::decode(const PlaybackLayout &layout, int startFrame, std::stop_token stop)
{
    try {
        if (stop.stop_requested() || cancelled_.load()) return;
        std::unique_ptr<DeviceProbeVideo> single;
        std::unique_ptr<QuadProbeVideo> quad;
        if (layout.sourceSet == VideoSourceSet::Single) single = std::make_unique<DeviceProbeVideo>(layout);
        else quad = std::make_unique<QuadProbeVideo>(layout, &cancelled_);
        int next = startFrame;
        while (!stop.stop_requested() && !cancelled_.load()) {
            {
                std::unique_lock lock(mutex_);
                changed_.wait_for(lock, std::chrono::milliseconds(20), [&] {
                    return stop.stop_requested() || cancelled_.load()
                        || (frames_.size() < 8 && next < layout.end);
                });
                if (stop.stop_requested() || cancelled_.load()) break;
                if (frames_.size() >= 8 || next >= layout.end) continue;
                next = std::max(next, desired_);
            }
            const auto rgba = single ? single->rgbaFrame(next) : quad->rgbaFrame(next);
            auto image = QImage(reinterpret_cast<const uchar *>(rgba.constData()), 640, 360,
                                640 * 4, QImage::Format_RGBA8888).copy();
            require(!image.isNull(), "queued screen frame allocation failed");
            std::lock_guard lock(mutex_);
            ++statistics_.decoded;
            frames_.push_back({next, std::move(image)});
            statistics_.maximumFrames = std::max(statistics_.maximumFrames, static_cast<int>(frames_.size()));
            qint64 bytes = 0;
            for (const auto &entry : frames_) bytes += entry.image.sizeInBytes();
            statistics_.maximumBytes = std::max(statistics_.maximumBytes, bytes);
            ++next;
            if (frames_.size() == 8 || next == layout.end) ready_ = true;
            changed_.notify_all();
        }
    } catch (const std::exception &error) {
        std::lock_guard lock(mutex_);
        statistics_.error = QString::fromUtf8(error.what());
        changed_.notify_all();
    }
}

} // 命名空间 sceneforge::probe
