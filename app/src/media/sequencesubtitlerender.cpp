#include "sequencesubtitlerender.h"
#include <QFontDatabase>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QSet>
#include <QUuid>
#include <cmath>
#include <numeric>
#include <stdexcept>

namespace sceneforge::media {
namespace {
FrameBoundary sampleTime(qint64 sample)
{
    const auto divisor = std::gcd(sample,qint64(48000));
    return {sample/divisor,48000/divisor};
}
bool fail(QString* error,const QString& message) { if (error) *error = message; return false; }
bool identity(const QString& id) { const QUuid value(id); return !value.isNull() && value.toString(QUuid::WithoutBraces) == id; }
bool drawSubtitle(const SequenceSubtitleCue& cue, const project::SequenceSubtitleStyle& style,
    const project::GraphicAnimationPose& pose, int width, int height, QPainter* painter, QString* error)
{
    QImage layer(width,height,QImage::Format_RGBA64);
    if (layer.isNull()) return fail(error,QStringLiteral("无法分配字幕合成画布。"));
    layer.fill(Qt::transparent); QPainter text(&layer);
    if (!text.isActive()) return fail(error,QStringLiteral("无法建立字幕合成画布。"));
    if (pose.opacity > 0 && pose.scaleX != 0 && pose.scaleY != 0) {
        const QRectF box(style.x*width,style.y*height,style.width*width,style.height*height);
        text.translate(box.center()+QPointF(pose.offsetX*width,pose.offsetY*height));
        text.rotate(pose.rotation); text.scale(pose.scaleX,pose.scaleY); text.translate(-box.center());
        text.setClipRect(box); text.fillRect(box,QColor(style.background));
        QFont font = style.fontFamily.isEmpty() ? QFontDatabase::systemFont(QFontDatabase::GeneralFont) : QFont(style.fontFamily);
        font.setPixelSize(std::max(1,int(std::lround(style.fontSize*height)))); font.setBold(style.bold);
        text.setFont(font); text.setPen(QColor(style.color)); text.setRenderHint(QPainter::TextAntialiasing);
        const int align = style.alignment == "left" ? Qt::AlignLeft : style.alignment == "right" ? Qt::AlignRight : Qt::AlignHCenter;
        text.drawText(box,align | Qt::AlignVCenter | Qt::TextWordWrap,cue.text);
    }
    text.end();
    if (pose.opacity < 1) for (int y = 0; y < height; ++y) {
        auto* row = reinterpret_cast<QRgba64*>(layer.scanLine(y));
        for (int x = 0; x < width; ++x) row[x].setAlpha(quint16(std::lround(row[x].alpha()*pose.opacity)));
    }
    painter->drawImage(0,0,layer); return true;
}
}
bool validateSequenceSubtitleOverlays(const QList<SequenceSubtitleOverlay>& overlays, QString* error)
{
    if (error) error->clear();
    if (overlays.size() > 128) return fail(error,QStringLiteral("字幕显示关联超过 128 条。"));
    QSet<QString> bindings; qsizetype count = 0, characters = 0;
    for (const auto& overlay : overlays) {
        if (!identity(overlay.bindingId) || bindings.contains(overlay.bindingId) || !overlay.style.enabled || overlay.cues.isEmpty())
            return fail(error,QStringLiteral("字幕合成关联重复、为空或包含未解析的样式。"));
        bindings.insert(overlay.bindingId);
        if (!project::validateSequenceSubtitleStyle(overlay.style,error)) return false;
        QSet<QString> segments;
        for (const auto& cue : overlay.cues) {
            characters += cue.text.size();
            if (++count > 10000 || characters > 2000000 || !identity(cue.segmentId) || segments.contains(cue.segmentId)
                || cue.text.trimmed().isEmpty() || cue.text.size() > 100000 || cue.text.contains(QChar::Null)
                || cue.firstSample < 0 || cue.endSample <= cue.firstSample || cue.endSample > 86400LL*48000
                || cue.contentOffsetSamples < 0 || cue.contentOffsetSamples > 86400LL*48000 - (cue.endSample-cue.firstSample))
                return fail(error,QStringLiteral("字幕正文、身份、精确时间或累计规模无效。"));
            segments.insert(cue.segmentId);
        }
    }
    return true;
}
bool validateSequenceSubtitleFonts(const QList<SequenceSubtitleOverlay>& overlays, QString* error)
{
    if (!validateSequenceSubtitleOverlays(overlays,error)) return false;
    if (overlays.isEmpty()) return true;
    if (!qobject_cast<QGuiApplication*>(QCoreApplication::instance()))
        return fail(error,QStringLiteral("字幕合成未建立字体运行环境。"));
    for (const auto& overlay : overlays) if (!overlay.style.fontFamily.isEmpty() && !QFontDatabase::hasFamily(overlay.style.fontFamily))
        return fail(error,QStringLiteral("字幕字体“%1”不可用，请选择已有的授权字体。").arg(overlay.style.fontFamily));
    return true;
}
bool compositeSequenceSubtitles(const QList<SequenceSubtitleOverlay>& overlays, FrameRate rate,
    SequenceVideoFrame* frame, QString* error)
{
    if (error) error->clear();
    if (!frame || frame->width <= 0 || frame->height <= 0 || frame->width > 8192 || frame->height > 8192
        || frame->rgba64.size() != qsizetype(frame->width)*frame->height*8)
        return fail(error,QStringLiteral("字幕合成目标画面无效。"));
    if (!validateSequenceSubtitleFonts(overlays,error)) return false;
    if (overlays.isEmpty()) return true;
    try {
        const auto time = frameBoundary(frame->position,rate);
        auto pixels = frame->rgba64;
        QImage image(reinterpret_cast<uchar*>(pixels.data()),frame->width,frame->height,frame->width*8,QImage::Format_RGBA64);
        QPainter painter(&image);
        if (!painter.isActive()) return fail(error,QStringLiteral("无法建立字幕输出画布。"));
        for (const auto& overlay : overlays) for (const auto& cue : overlay.cues) {
            if (project::compareGraphicAnimationTimes(time,sampleTime(cue.firstSample)) < 0
                || project::compareGraphicAnimationTimes(time,sampleTime(cue.endSample)) >= 0) continue;
            project::GraphicAnimationPose pose;
            if (overlay.style.animation && !project::evaluateGraphicAnimation(*overlay.style.animation,
                subtractFrameBoundaries(time,sampleTime(cue.firstSample-cue.contentOffsetSamples)),&pose,error)) return false;
            if (!drawSubtitle(cue,overlay.style,pose,frame->width,frame->height,&painter,error)) return false;
        }
        painter.end(); frame->rgba64 = std::move(pixels); return true;
    } catch (const std::exception&) { return fail(error,QStringLiteral("字幕动画时间或画面范围无效，原画面保持。")); }
}
}
