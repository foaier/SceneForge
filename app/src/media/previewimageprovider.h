#pragma once
#include "previewframemailbox.h"
#include <QQuickImageProvider>
#include <memory>

namespace sceneforge::media {
// 图像提供器由 QML 引擎拥有，仅共享线程安全画面邮箱，不持有控制器裸指针。
class PreviewImageProvider final : public QQuickImageProvider {
public:
    explicit PreviewImageProvider(std::shared_ptr<PreviewFrameMailbox> frames)
        : QQuickImageProvider(QQuickImageProvider::Image), m_frames(std::move(frames)) {}
    QImage requestImage(const QString&, QSize* size, const QSize&) override {
        const auto image = m_frames->state().image;
        if (size) *size = image.size();
        return image;
    }
private:
    std::shared_ptr<PreviewFrameMailbox> m_frames;
};
}
