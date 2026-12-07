#pragma once

#include "deviceplaybackgraph.h"
#include <QImage>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

namespace sceneforge::probe {

struct FrameQueueStats {
    int decoded = 0;
    int misses = 0;
    int maximumFrames = 0;
    qint64 maximumBytes = 0;
    QString error;
};

struct QueuedPicture {
    int frame = -1;
    QImage image;
};

// 视频图只在解码线程使用；预备最多八帧，设备查询只取已有帧，不调用解码器。
class ScreenFrameQueue final {
public:
    ScreenFrameQueue(const PlaybackLayout &layout, int startFrame, const std::atomic_bool &cancelled);
    ~ScreenFrameQueue();
    bool waitReady();
    QueuedPicture take(int frame);
    FrameQueueStats statistics();

private:
    void decode(const PlaybackLayout &layout, int startFrame, std::stop_token stop);
    const std::atomic_bool &cancelled_;
    const int startFrame_;
    const int endFrame_;
    std::mutex mutex_;
    std::condition_variable changed_;
    std::deque<QueuedPicture> frames_;
    int desired_;
    bool ready_ = false;
    FrameQueueStats statistics_;
    std::jthread worker_;
};

} // 命名空间 sceneforge::probe
