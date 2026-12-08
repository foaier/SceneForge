#include "sequenceimagerender.h"
#include "stillimage.h"
#include "../project/visualasset.h"
#include <cmath>

namespace sceneforge::media {
namespace {
QString key(const project::SequenceImageSource& source)
{ return source.assetId + (source.allowUntaggedSRgb ? "/assume-srgb" : "/tagged"); }
}
bool SequenceImageRenderer::prepare(const SequenceRenderSnapshot& snapshot, QSize displaySize,
    std::shared_ptr<std::atomic_bool> cancelled, QString* error)
{
    if (error) error->clear();
    if (m_cancelled || !cancelled || !displaySize.isValid()) { if (error) *error = QStringLiteral("图片画面任务上下文无效或已准备。"); return false; }
    m_cancelled = std::move(cancelled);
    for (const auto& image : snapshot.images) m_sources.insert(image.assetId, image);
    QMap<QString, project::SequenceImageSource> requests;
    for (const auto& track : snapshot.sequence.graphicTracks) if (track.visible) for (const auto& clip : track.clips) if (clip.image) {
        const auto id = key(*clip.image); requests.insert(id, *clip.image);
        const auto scale = [&](const char* parameter) {
            if (!clip.animation || !clip.animation->enabled) return 1.;
            const auto& curve = clip.animation->parameters[QLatin1String(parameter)];
            double maximum = curve.keys.isEmpty() ? std::abs(curve.value) : 0;
            for (const auto& keyframe : curve.keys) maximum = std::max(maximum,std::abs(keyframe.value));
            return maximum;
        };
        // 解码器保持原图比例；两维均按最大轴缩放，避免另一维限制单轴放大的清晰度。
        const auto maximumScale = std::max(scale("scaleX"), scale("scaleY"));
        const QSize size(std::max(1, int(std::ceil(displaySize.width() * clip.width * maximumScale))),
            std::max(1, int(std::ceil(displaySize.height() * clip.height * maximumScale))));
        m_sizes[id] = m_sizes.value(id, QSize(1, 1)).expandedTo(size);
    }
    for (const auto& request : requests) if (image(request, error).isNull()) return false;
    return true;
}
QImage SequenceImageRenderer::image(const project::SequenceImageSource& source, QString* error)
{
    if (error) error->clear();
    if (!m_cancelled || m_cancelled->load()) { if (error) *error = QStringLiteral("图片画面任务尚未准备或已取消。"); return {}; }
    const auto id = key(source);
    const auto found = m_sources.constFind(source.assetId);
    if (found == m_sources.cend() || found->sha256 != source.sha256 || !m_sizes.contains(id)) {
        if (error) *error = QStringLiteral("图片画面任务缺少原图身份或显示范围。");
        return {};
    }
    if (auto* cached = m_cache.object(id)) return *cached;
    auto size = m_sizes[id];
    if (qint64(size.width()) * size.height() > project::maximumVisualImagePixels) size = {};
    StillImageFrame decoded;
    if (!decodeStillImage(found->path, source.sha256, source.allowUntaggedSRgb, size, *m_cancelled, &decoded, error)) return {};
    auto result = decoded.image;
    m_originalSizes[id] = decoded.facts.orientedSize;
    m_cache.insert(id, new QImage(result), int(result.sizeInBytes()));
    return result;
}
QSize SequenceImageRenderer::originalSize(const project::SequenceImageSource& source) const
{ return m_originalSizes.value(key(source)); }
} // 命名空间 sceneforge::media
