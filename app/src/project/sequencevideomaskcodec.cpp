#include "sequencevideomaskcodec.h"
#include <QJsonArray>
#include <QStringList>
#include <cmath>
#include <stdexcept>

namespace sceneforge::project {
namespace {
void check(bool ok) { if (!ok) throw std::invalid_argument("遮罩字段、类型或数据量不符合要求。"); }
QJsonObject object(const QJsonValue& value, QStringList fields)
{ check(value.isObject()); const auto result = value.toObject(); fields.sort(); check(result.keys() == fields); return result; }
QString string(const QJsonValue& value) { check(value.isString()); return value.toString(); }
QJsonArray contoursJson(const QList<SequenceMaskContour>& contours)
{
    QJsonArray result;
    for (const auto& contour : contours) {
        QJsonArray points;
        for (const auto& point : contour.points) points.append(QJsonArray{point.x(), point.y()});
        result.append(QJsonObject{{"id", contour.id}, {"points", points}});
    }
    return result;
}
QList<SequenceMaskContour> readContours(const QJsonValue& value, qsizetype* total)
{
    check(value.isArray()); const auto array = value.toArray(); check(!array.isEmpty() && array.size() <= 128);
    QList<SequenceMaskContour> result; qsizetype count = 0;
    for (const auto& entry : array) {
        const auto item = object(entry, {"id", "points"}); SequenceMaskContour contour; contour.id = string(item["id"]);
        check(item["points"].isArray()); const auto points = item["points"].toArray();
        count += points.size(); *total += points.size(); check(points.size() >= 3 && count <= 4096 && *total <= 65536);
        for (const auto& point : points) {
            check(point.isArray()); const auto coordinates = point.toArray(); check(coordinates.size() == 2);
            for (const auto& coordinate : coordinates) check(coordinate.isDouble() && std::isfinite(coordinate.toDouble())
                && coordinate.toDouble() >= -4 && coordinate.toDouble() <= 4);
            contour.points.append(QPointF(coordinates[0].toDouble(), coordinates[1].toDouble()));
        }
        result.append(contour);
    }
    return result;
}
}
QJsonObject sequenceVideoMaskJson(const SequenceVideoMask& mask)
{
    QJsonArray keys;
    for (const auto& key : mask.keys) keys.append(QJsonObject{{"frame", key.frame}, {"interpolation", key.interpolation}, {"contours", contoursJson(key.contours)}});
    return {{"inverted", mask.inverted}, {"contours", contoursJson(mask.contours)}, {"keys", keys}};
}
SequenceVideoMask readSequenceVideoMask(const QJsonValue& value)
{
    const auto input = object(value, {"inverted", "contours", "keys"}); SequenceVideoMask result; qsizetype total = 0;
    check(input["inverted"].isBool()); result.inverted = input["inverted"].toBool(); result.contours = readContours(input["contours"], &total);
    check(input["keys"].isArray()); const auto keys = input["keys"].toArray(); check(keys.size() <= 512);
    for (const auto& entry : keys) {
        const auto key = object(entry, {"frame", "interpolation", "contours"}); const auto frame = key["frame"];
        check(frame.isDouble() && std::isfinite(frame.toDouble()) && std::floor(frame.toDouble()) == frame.toDouble()
            && frame.toDouble() >= 0 && frame.toDouble() <= 86400LL * 240);
        result.keys.append({qint64(frame.toDouble()), string(key["interpolation"]), readContours(key["contours"], &total)});
    }
    return result;
}
}
