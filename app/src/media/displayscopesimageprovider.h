#pragma once
#include "displayscopescontroller.h"
#include <QQuickImageProvider>

namespace sceneforge::media {
class DisplayScopesImageProvider final : public QQuickImageProvider {
public:
    explicit DisplayScopesImageProvider(std::shared_ptr<DisplayScopesMailbox> images)
        : QQuickImageProvider(QQuickImageProvider::Image), m_images(std::move(images)) {}
    QImage requestImage(const QString& id, QSize* size, const QSize&) override {
        const auto parts = id.split('/'); bool ok = false;
        const auto revision = parts.size() == 2 ? parts[1].toULongLong(&ok) : 0;
        const auto image = ok ? m_images->image(revision, parts[0]) : QImage{};
        if (size) *size = image.size();
        return image;
    }
private:
    std::shared_ptr<DisplayScopesMailbox> m_images;
};
}
