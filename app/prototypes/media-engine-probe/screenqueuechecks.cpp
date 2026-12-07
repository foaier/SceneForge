#include "screenqueuechecks.h"
#include "screenframequeue.h"
#include <QDir>
#include <QElapsedTimer>
#include <QTemporaryDir>
#include <QThread>
#include <iostream>
#include <limits>

namespace sceneforge::probe {
namespace {

template<typename Operation> void rejects(Operation operation)
{
    bool rejected = false;
    try { operation(); } catch (const std::exception &) { rejected = true; }
    require(rejected, "invalid queue input was accepted");
}

void checkMarker(const QImage &image, const PlaybackLayout &layout, int frame)
{
    require(image.size() == QSize(640, 360), "queue returned no complete RGBA picture");
    const int local = frame % layout.cycleEnd;
    const bool gap = local >= layout.firstEnd && local < layout.secondStart;
    const int marker = local < layout.firstEnd ? 5 + local : 137 + local - layout.secondStart;
    for (int bit = 0; bit < 8; ++bit) {
        const auto color = image.pixelColor(bit * 80 + 40, 180);
        require(gap ? color.red() <= 8 : (color.red() > 128) == (((marker >> bit) & 1) != 0),
                "queue returned the wrong source/frame after advancing");
    }
}

// 临时切换到无素材目录，只影响本测试进程；离开作用域恢复，绝不移走已有样例。
class CurrentDirectory final {
public:
    explicit CurrentDirectory(const QString &path) : previous_(QDir::currentPath()) {
        require(QDir::setCurrent(path), "cannot enter missing-source fixture directory");
    }
    ~CurrentDirectory() { QDir::setCurrent(previous_); }
private:
    QString previous_;
};

} // 匿名命名空间

void checkScreenQueue()
{
    const PlaybackLayout layout(60000, 30);
    std::atomic_bool cancelled(false);
    rejects([] { PlaybackLayout invalid(60000, std::numeric_limits<int>::max()); });
    rejects([] { PlaybackLayout invalid(std::numeric_limits<int>::max(), 1); });
    rejects([&] { ScreenFrameQueue invalid(layout, -1, cancelled); });
    rejects([&] { ScreenFrameQueue invalid(layout, layout.end, cancelled); });
    {
        ScreenFrameQueue queue(layout, 0, cancelled);
        require(queue.waitReady(), "real file queue did not become ready");
        checkMarker(queue.take(0).image, layout, 0);
        QThread::msleep(75);
        const auto full = queue.statistics();
        require(full.decoded == 8 && full.maximumFrames == 8 && full.maximumBytes == 7372800,
                "decoder ignored backpressure while the consumer stood still");
        rejects([&] { queue.take(layout.end); });
        rejects([&] { queue.take(-1); });
        QElapsedTimer waiting;
        waiting.start();
        QueuedPicture last;
        while (last.frame != layout.end - 1 && waiting.elapsed() < 3000) {
            last = queue.take(layout.end - 1);
            require(last.frame <= layout.end - 1, "queue returned a future picture");
            if (!last.image.isNull()) checkMarker(last.image, layout, last.frame);
            if (last.frame != layout.end - 1) QThread::msleep(2);
        }
        require(last.frame == layout.end - 1, "queue never caught up to the requested last frame");
        checkMarker(last.image, layout, layout.end - 1);
        const auto final = queue.statistics();
        require(final.error.isEmpty() && final.maximumFrames <= 8 && final.decoded <= 9,
                "queue decoded the entire skipped range or lost its memory bound");
    }
    require(!cancelled.load(), "normal queue destruction changed the session cancellation flag");
    {
        ScreenFrameQueue tail(layout, layout.end - 1, cancelled);
        require(tail.waitReady(), "single remaining frame waited for an impossible eight-frame buffer");
        checkMarker(tail.take(layout.end - 1).image, layout, layout.end - 1);
        require(tail.statistics().decoded == 1, "tail decoded outside the requested range");
    }
    {
        ScreenFrameQueue queue(layout, 0, cancelled);
        require(queue.waitReady(), "queue preparation before cancellation failed");
        cancelled = true;
        require(!queue.waitReady(), "cancelled queue reported ready");
    }
    cancelled = true;
    {
        ScreenFrameQueue queue(layout, 0, cancelled);
        require(!queue.waitReady() && queue.statistics().decoded == 0,
                "pre-cancelled queue decoded source pictures");
    }
    cancelled = false;
    {
        QTemporaryDir directory;
        require(directory.isValid(), "missing-source temporary directory unavailable");
        CurrentDirectory scope(directory.path());
        ScreenFrameQueue queue(layout, 0, cancelled);
        require(!queue.waitReady() && !queue.statistics().error.isEmpty()
                    && queue.statistics().decoded == 0,
                "missing video source became a successful black picture");
    }
    {
        ScreenFrameQueue recovered(layout, layout.firstEnd, cancelled);
        require(recovered.waitReady(), "source error leaked state into a new queue");
        checkMarker(recovered.take(layout.firstEnd).image, layout, layout.firstEnd);
    }
    std::cout << "PASS real RGBA queue: eight-frame backpressure, skip/tail identity, invalid ranges, "
                 "pre/mid cancellation, missing source and recovery\n";
}

} // 命名空间 sceneforge::probe
