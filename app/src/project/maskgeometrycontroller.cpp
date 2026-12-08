#include "maskgeometrycontroller.h"
#include "sequencevideomaskcodec.h"
#include "../media/maskframe.h"
#include <QBuffer>
#include <QJsonArray>
#include <QUuid>
#include <algorithm>
#include <cmath>
#include <iterator>
#include <numbers>
#include <stdexcept>

namespace sceneforge::project {
namespace {
QVariantMap contourValue(const QString& id, const QPolygonF& points)
{
    QVariantList vertices;
    for (const auto& point : points) vertices.append(QVariant(QVariantList{point.x(), point.y()}));
    return {{"id", id}, {"points", vertices}};
}
}
QVariantMap MaskGeometryController::sample(const QVariantMap& value, double frame, double firstFrame, double endFrame, double aspect) const
{
    const auto fail = [](const QString& text) { return QVariantMap{{"ready", false}, {"error", text}}; };
    const auto integer = [](double v) { return std::isfinite(v) && v >= 0 && v <= 86400LL * 240 && std::floor(v) == v; };
    if (!integer(frame) || !integer(firstFrame) || !integer(endFrame) || frame < firstFrame || frame >= endFrame
        || !std::isfinite(aspect) || aspect < 1. / 16 || aspect > 16)
        return fail(QStringLiteral("请输入作用范围内的整数原素材帧号，并确认画幅有效。"));
    try {
        const auto mask = readSequenceVideoMask(QJsonObject::fromVariantMap(value)); QString error;
        if (!validateSequenceVideoMask(mask, qint64(firstFrame), qint64(endFrame), &error)) return fail(error);
        const auto polygons = sequenceVideoMaskContours(mask, qint64(frame));
        const QList<SequenceMaskContour>* identities = &mask.contours;
        if (!mask.keys.isEmpty()) {
            const auto next = std::upper_bound(mask.keys.cbegin(), mask.keys.cend(), frame,
                [](double at, const auto& key) { return at < key.frame; });
            identities = &(next == mask.keys.cbegin() ? next->contours : std::prev(next)->contours);
        }
        QVariantList contours;
        for (qsizetype i = 0; i < polygons.size(); ++i) contours.append(contourValue((*identities)[i].id, polygons[i]));
        const QSize size = aspect >= 1 ? QSize(384, std::max(1, int(std::lround(384 / aspect))))
            : QSize(std::max(1, int(std::lround(384 * aspect))), 384);
        QImage source(size, QImage::Format_RGBA64); source.fill(Qt::white); QImage shape;
        media::FrameMaskSettings settings; settings.contours = polygons; settings.inverted = mask.inverted;
        if (!media::applyFrameMask(source, settings, &shape, &error)) return fail(error);
        QByteArray encoded; QBuffer buffer(&encoded);
        if (!buffer.open(QIODevice::WriteOnly) || !shape.save(&buffer, "PNG")) return fail(QStringLiteral("无法生成遮罩形状示意。"));
        return {{"ready", true}, {"contours", contours}, {"preview", QStringLiteral("data:image/png;base64,") + QString::fromLatin1(encoded.toBase64())}};
    } catch (const std::exception& failure) { return fail(QString::fromUtf8(failure.what())); }
}
QVariantMap MaskGeometryController::newContour(const QString& kind) const
{
    QPolygonF points;
    if (kind == "rectangle") points = {{.25, .25}, {.75, .25}, {.75, .75}, {.25, .75}};
    else if (kind == "ellipse") {
        // 闭合折线保留可编辑顶点，后续所有关键帧沿用同一身份和点顺序。
        for (int i = 0; i < 32; ++i) {
            const double angle = 2 * std::numbers::pi * i / 32;
            points.append({.5 + .25 * std::cos(angle), .5 + .25 * std::sin(angle)});
        }
    } else return {};
    return contourValue(QUuid::createUuid().toString(QUuid::WithoutBraces), points);
}
}
