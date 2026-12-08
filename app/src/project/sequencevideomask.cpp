#include "sequencevideomask.h"
#include <QSet>
#include <QStringList>
#include <QUuid>
#include <algorithm>
#include <cmath>
#include <iterator>

namespace sceneforge::project {
namespace {
bool validContours(const QList<SequenceMaskContour>& contours, qsizetype* total)
{
    if (contours.isEmpty() || contours.size() > 128) return false;
    QSet<QString> ids; qsizetype points = 0;
    for (const auto& contour : contours) {
        const auto uuid = QUuid::fromString(contour.id);
        if (uuid.isNull() || uuid.toString(QUuid::WithoutBraces) != contour.id || ids.contains(contour.id) || contour.points.size() < 3) return false;
        ids.insert(contour.id); points += contour.points.size();
        for (const auto& point : contour.points) if (!std::isfinite(point.x()) || !std::isfinite(point.y())
            || point.x() < -4 || point.x() > 4 || point.y() < -4 || point.y() > 4) return false;
    }
    *total += points; return points <= 4096 && *total <= 65536;
}
bool matchingTopology(const QList<SequenceMaskContour>& first, const QList<SequenceMaskContour>& last)
{
    if (first.size() != last.size()) return false;
    for (const auto& contour : first) {
        const auto found = std::find_if(last.cbegin(), last.cend(), [&](const auto& value) { return value.id == contour.id; });
        if (found == last.cend() || found->points.size() != contour.points.size()) return false;
    }
    return true;
}
QList<QPolygonF> polygons(const QList<SequenceMaskContour>& contours)
{
    QList<QPolygonF> result; result.reserve(contours.size());
    for (const auto& contour : contours) result.append(contour.points);
    return result;
}
}
bool validateSequenceVideoMask(const SequenceVideoMask& mask, qint64 firstFrame, qint64 endFrame, QString* error)
{
    if (error) error->clear();
    const auto fail = [&](const QString& text) { if (error) *error = text; return false; };
    qsizetype total = 0;
    if (firstFrame < 0 || endFrame <= firstFrame || endFrame > 86400LL * 240 || mask.keys.size() > 512 || !validContours(mask.contours, &total))
        return fail(QStringLiteral("遮罩范围、轮廓身份或数量无效；每形状最多 128 个轮廓／4096 个顶点。"));
    const SequenceMaskKey* previous = nullptr;
    for (const auto& key : mask.keys) {
        if (key.frame < firstFrame || key.frame >= endFrame || (previous && key.frame <= previous->frame)
            || !QStringList{"linear", "smooth", "hold"}.contains(key.interpolation) || !validContours(key.contours, &total))
            return fail(QStringLiteral("遮罩关键帧须在范围内严格递增；最多 512 帧，常量与全部关键帧合计最多 65536 个顶点。"));
        if (previous && previous->interpolation != "hold" && !matchingTopology(previous->contours, key.contours))
            return fail(QStringLiteral("连续插值的轮廓身份与顶点数量须对应；增删顶点或孔洞时请将前一关键帧改为保持。"));
        previous = &key;
    }
    return true;
}
QList<QPolygonF> sequenceVideoMaskContours(const SequenceVideoMask& mask, qint64 sourceFrame)
{
    if (mask.keys.isEmpty()) return polygons(mask.contours);
    const auto next = std::upper_bound(mask.keys.cbegin(), mask.keys.cend(), sourceFrame,
        [](qint64 frame, const SequenceMaskKey& key) { return frame < key.frame; });
    if (next == mask.keys.cbegin()) return polygons(next->contours);
    const auto& first = *std::prev(next);
    if (next == mask.keys.cend() || first.interpolation == "hold") return polygons(first.contours);
    double progress = double(sourceFrame - first.frame) / double(next->frame - first.frame);
    if (first.interpolation == "smooth") progress = progress * progress * (3 - 2 * progress);
    QList<QPolygonF> result;
    for (const auto& contour : first.contours) {
        const auto last = std::find_if(next->contours.cbegin(), next->contours.cend(), [&](const auto& value) { return value.id == contour.id; });
        QPolygonF points; points.reserve(contour.points.size());
        for (qsizetype i = 0; i < contour.points.size(); ++i) points.append(QPointF(
            std::lerp(contour.points[i].x(), last->points[i].x(), progress), std::lerp(contour.points[i].y(), last->points[i].y(), progress)));
        result.append(points);
    }
    return result;
}
}
