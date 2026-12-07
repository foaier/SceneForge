#pragma once

#include "deviceplaybackgraph.h"
#include "screenframequeue.h"
#include <QImage>
#include <mutex>
#include <thread>

namespace sceneforge::probe {

struct ScreenSnapshot {
    QImage image;
    int frame = -1;
    qint64 played = 0;
    quint64 revision = 0;
    quint64 overwritten = 0;
    int skippedFrames = 0;
    int maximumPublishedLagFrames = 0;
    int lastFrameAtAudioEnd = -1;
    quint64 publishedBeforeAudioEnd = 0;
    qint64 completionFrameWaitMilliseconds = 0;
    FrameQueueStats queue;
    bool paused = false;
    bool finished = false;
    bool success = false;
    bool cancelled = false;
    QString error;
};

// 每次定位使用独立会话；旧会话退出前不会启动下一个设备，邮箱只留一张最新画面。
class ScreenSession final {
public:
    ScreenSession(const PlaybackLayout &layout, int startFrame, bool paused);
    ~ScreenSession();
    ScreenSession(const ScreenSession &) = delete;
    ScreenSession &operator=(const ScreenSession &) = delete;
    ScreenSnapshot snapshot(bool consume = false);
    void pause(bool value) noexcept { paused_.store(value); }
    void cancel() noexcept { cancelled_.store(true); }

private:
    void run(const PlaybackLayout &layout, int startFrame);
    std::atomic_bool paused_;
    std::atomic_bool cancelled_{false};
    std::mutex mutex_;
    ScreenSnapshot state_;
    quint64 consumed_ = 0;
    std::thread worker_;
};

} // 命名空间 sceneforge::probe
