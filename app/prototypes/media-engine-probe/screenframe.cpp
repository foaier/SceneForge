#include "screenframe.h"
#include <QPainter>

namespace sceneforge::probe {

ScreenFrame::ScreenFrame(QQuickItem *parent) : QQuickPaintedItem(parent)
{
    setOpaquePainting(true);
    setAntialiasing(false);
}

void ScreenFrame::display(const QImage &image, int frame, quint64 generation)
{
    image_ = image;
    frame_ = frame;
    generation_ = generation;
    update();
}

void ScreenFrame::paint(QPainter *painter)
{
    painter->fillRect(boundingRect(), Qt::black);
    if (!image_.isNull()) painter->drawImage(boundingRect(), image_);
    ++paints_;
    std::lock_guard lock(statisticsMutex_);
    if (statistics_.generation != generation_) {
        statistics_ = {};
        statistics_.generation = generation_;
    }
    if (frame_ >= 0 && frame_ != statistics_.last) {
        if (statistics_.first < 0) statistics_.first = frame_;
        else statistics_.skipped += std::max(0, frame_ - statistics_.last - 1);
        statistics_.last = frame_;
        ++statistics_.uniqueFrames;
    }
}

ScreenRenderStats ScreenFrame::renderStatistics() const
{
    std::lock_guard lock(statisticsMutex_);
    return statistics_;
}

} // 命名空间 sceneforge::probe
