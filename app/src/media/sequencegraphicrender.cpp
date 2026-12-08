#include "sequencegraphicrender.h"
#include "sequenceimagerender.h"
#include <QFontDatabase>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <cmath>
#include <exception>

namespace sceneforge::media {
namespace {
bool drawGraphic(const project::SequenceGraphicClip& clip, const QRectF& box, int height,
    QPainter* painter, SequenceImageRenderer* images, QString* error)
{
    painter->setRenderHint(QPainter::Antialiasing); painter->setRenderHint(QPainter::TextAntialiasing);
    painter->setClipRect(box,Qt::IntersectClip);
    const QColor color(clip.color);
    if (clip.image) {
        const auto original = images ? images->image(*clip.image,error) : QImage{};
        if (original.isNull()) {
            if (error && error->isEmpty()) *error = QStringLiteral("图片原件尚未完成实际解码。");
            return false;
        }
        // 构图使用原件的方向尺寸，不从缩略图的取整栅格反推比例。
        const auto size = QSizeF(images->originalSize(*clip.image)).scaled(box.size(),Qt::KeepAspectRatio);
        const QRectF target(box.center()-QPointF(size.width()/2,size.height()/2),size);
        painter->setOpacity(clip.image->opacity); painter->setRenderHint(QPainter::SmoothPixmapTransform);
        painter->drawImage(target,original);
    } else if (clip.kind == "text") {
        QFont font(clip.fontFamily); font.setPixelSize(std::max(1,int(std::lround(clip.fontSize*height)))); font.setBold(clip.bold);
        painter->setFont(font); painter->setPen(color);
        const int alignment = clip.alignment == "left" ? Qt::AlignLeft : clip.alignment == "right" ? Qt::AlignRight : Qt::AlignHCenter;
        painter->drawText(box,alignment | Qt::AlignVCenter | Qt::TextWordWrap,clip.text);
    } else {
        painter->setPen(Qt::NoPen); painter->setBrush(color);
        if (clip.kind == "ellipse") painter->drawEllipse(box); else painter->drawRect(box);
    }
    return true;
}
}
bool validateSequenceGraphicFonts(const project::EditSequenceDraft& sequence, QString* error)
{
    for (const auto& track : sequence.graphicTracks) if (track.visible) for (const auto& clip : track.clips) if (clip.kind == "text") {
        if (!qobject_cast<QGuiApplication*>(QCoreApplication::instance()) || !QFontDatabase::hasFamily(clip.fontFamily)) {
            if (error) *error = QStringLiteral("标题“%1”的字体“%2”不可用，请安装已获授权的字体或在标题中明确选择其他字体。").arg(clip.name, clip.fontFamily);
            return false;
        }
    }
    return true;
}
bool compositeSequenceGraphics(const project::EditSequenceDraft& sequence, SequenceVideoFrame* frame, QString* error, SequenceImageRenderer* images)
{
    if (error) error->clear();
    if (!frame || frame->width <= 0 || frame->height <= 0 || frame->width > 8192 || frame->height > 8192
        || frame->rgba64.size() != qsizetype(frame->width) * frame->height * 8) {
        if (error) *error = QStringLiteral("图形合成的目标画面无效。");
        return false;
    }
    if (sequence.graphicTracks.isEmpty()) return true;
    // 仅在全部图层绘制成功后交付；中途失效不能把半张成片写回调用者。
    auto pixels = frame->rgba64;
    QImage image(reinterpret_cast<uchar*>(pixels.data()), frame->width, frame->height, frame->width * 8, QImage::Format_RGBA64);
    QPainter painter(&image);
    if (!painter.isActive()) { if (error) *error = QStringLiteral("无法建立图形合成画布。"); return false; }
    try {
    for (const auto& track : sequence.graphicTracks) if (track.visible) for (const auto& clip : track.clips) {
        if (frame->position < frameAtBoundary(clip.start, sequence.frameRate) || frame->position >= frameAtBoundary(clip.end, sequence.frameRate)) continue;
        const QRectF box(clip.x * frame->width, clip.y * frame->height, clip.width * frame->width, clip.height * frame->height);
        project::GraphicAnimationPose pose;
        if (clip.animation && !project::evaluateGraphicAnimation(*clip.animation,
            subtractFrameBoundaries(frameBoundary(frame->position,sequence.frameRate),clip.start),&pose,error)) return false;
        if (pose == project::GraphicAnimationPose{}) {
            painter.save(); const auto ok = drawGraphic(clip,box,frame->height,&painter,images,error); painter.restore();
            if (!ok) return false;
        } else {
            QImage layer(frame->width,frame->height,QImage::Format_RGBA64);
            if (layer.isNull()) { if (error) *error = QStringLiteral("无法分配图形动画画布。"); return false; }
            layer.fill(Qt::transparent); QPainter local(&layer);
            if (!local.isActive()) { if (error) *error = QStringLiteral("无法建立图形动画画布。"); return false; }
            if (pose.scaleX != 0 && pose.scaleY != 0 && pose.opacity > 0) {
                local.translate(box.center()+QPointF(pose.offsetX*frame->width,pose.offsetY*frame->height));
                local.rotate(pose.rotation); local.scale(pose.scaleX,pose.scaleY); local.translate(-box.center());
                if (!drawGraphic(clip,box,frame->height,&local,images,error)) return false;
            }
            local.end();
            // 全局透明度直接作用于 16 位 alpha，避免 QPainter 全局透明度的低精度量化。
            if (pose.opacity < 1) for (int y = 0; y < layer.height(); ++y) {
                auto* row = reinterpret_cast<QRgba64*>(layer.scanLine(y));
                for (int x = 0; x < layer.width(); ++x) row[x].setAlpha(quint16(std::lround(row[x].alpha()*pose.opacity)));
            }
            painter.drawImage(0,0,layer);
        }
    }
    } catch (const std::exception&) { if (error) *error = QStringLiteral("图形动画范围或时间精度无效，当前画面保持不变。"); return false; }
    painter.end(); frame->rgba64 = std::move(pixels); return true;
}
} // 命名空间 sceneforge::media
