#pragma once
#include "sequencerendersnapshot.h"
#include <QCache>
#include <QImage>
#include <QMap>

namespace sceneforge::media {
// 单个画面任务的有界解码缓存；内容过多时逐项淘汰，不把整部作品的原图驻留内存。
class SequenceImageRenderer final {
public:
    bool prepare(const SequenceRenderSnapshot& snapshot, QSize displaySize,
        std::shared_ptr<std::atomic_bool> cancelled, QString* error);
    QImage image(const project::SequenceImageSource& source, QString* error);
    QSize originalSize(const project::SequenceImageSource& source) const;
private:
    QMap<QString, SequenceRenderImage> m_sources;
    QMap<QString, QSize> m_sizes;
    QMap<QString, QSize> m_originalSizes;
    QCache<QString, QImage> m_cache{128 * 1024 * 1024};
    std::shared_ptr<std::atomic_bool> m_cancelled;
};
} // 命名空间 sceneforge::media
