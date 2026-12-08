#include "sequencelayeredrender.h"
#include "sequencetransitionrender.h"
#include <stdexcept>

namespace sceneforge::media {
bool renderSequenceVideoLayers(const SequenceRenderSnapshot& snapshot, SequenceVideoSourcePool* pool, QSize size,
    qint64 position, const std::atomic_bool& cancelled, SequenceVideoFrame* output, QString* error,
    const QList<project::ResolvedVideoTransition>& transitions)
{
    if (error) error->clear();
    const auto fail = [&](const QString& text) { if (error) *error = text; return false; };
    if (!pool || !output || size.isEmpty()) return fail(QStringLiteral("缺少画面效果合成输入。"));
    try {
        QImage image(size, QImage::Format_RGBA64); image.fill(Qt::black);
        if (image.isNull()) return fail(QStringLiteral("无法分配画面效果画布。"));
        // 与普通轨道一致，列表末端在上；一帧内仅保留一份来源解码器及有界中间画布。
        for (const auto& track : snapshot.sequence.videoTracks) if (track.visible)
            if (!renderSequenceVideoTrack(snapshot, pool, track, transitions, position, cancelled, &image, error)) return false;
        if (cancelled.load()) return fail(QStringLiteral("画面效果合成已取消。"));
        *output = {position, size.width(), size.height(), QByteArray(reinterpret_cast<const char*>(image.constBits()), image.sizeInBytes())};
        return true;
    } catch (const std::exception& exception) { return fail(QString::fromUtf8(exception.what())); }
}
} // 命名空间 sceneforge::media
