#pragma once

#include <QImage>
#include <QQuickPaintedItem>
#include <atomic>
#include <mutex>

namespace sceneforge::probe {

struct ScreenRenderStats {
    quint64 generation = 0;
    int uniqueFrames = 0;
    int first = -1;
    int last = -1;
    int skipped = 0;
};

// 原型的单个 Qt Quick 呈现节点，不拥有媒体解码器或设备。
class ScreenFrame : public QQuickPaintedItem {
    Q_OBJECT
public:
    explicit ScreenFrame(QQuickItem *parent = nullptr);
    void display(const QImage &image, int frame, quint64 generation);
    void paint(QPainter *painter) override;
    int frame() const noexcept { return frame_; }
    quint64 generation() const noexcept { return generation_; }
    quint64 paints() const noexcept { return paints_.load(); }
    ScreenRenderStats renderStatistics() const;

private:
    QImage image_;
    int frame_ = -1;
    quint64 generation_ = 0;
    std::atomic<quint64> paints_{0};
    mutable std::mutex statisticsMutex_;
    ScreenRenderStats statistics_;
};

} // 命名空间 sceneforge::probe
