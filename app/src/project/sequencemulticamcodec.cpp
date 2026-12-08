#include "sequencemulticamcodec.h"
#include <QJsonObject>
#include <stdexcept>

namespace sceneforge::project {
namespace {
void check(bool value) { if (!value) throw std::invalid_argument("多机位字段或类型损坏。"); }
QJsonObject object(const QJsonValue& value, QStringList keys)
{ check(value.isObject()); const auto result = value.toObject(); keys.sort(); check(result.keys() == keys); return result; }
QString text(const QJsonObject& value, const char* key) { check(value[key].isString()); return value[key].toString(); }
}
QJsonArray sequenceMulticamJson(const QList<SequenceMulticamGroup>& groups)
{
    QJsonArray result;
    for (const auto& group : groups) result.append(QJsonObject{{"id", group.id}, {"name", group.name}, {"syncGroupId", group.syncGroupId},
        {"audioId", group.audioId}, {"outputTrackId", group.outputTrackId}, {"cameraIds", QJsonArray::fromStringList(group.cameraIds)}});
    return result;
}
QList<SequenceMulticamGroup> readSequenceMulticam(const QJsonValue& value)
{
    check(value.isArray() && value.toArray().size() <= 128); QList<SequenceMulticamGroup> result;
    for (const auto& item : value.toArray()) {
        const auto row = object(item, {"id", "name", "syncGroupId", "audioId", "outputTrackId", "cameraIds"});
        SequenceMulticamGroup group{text(row, "id"), text(row, "name"), text(row, "syncGroupId"), text(row, "audioId"), text(row, "outputTrackId"), {}};
        check(row["cameraIds"].isArray() && row["cameraIds"].toArray().size() <= 16);
        for (const auto& camera : row["cameraIds"].toArray()) { check(camera.isString()); group.cameraIds.append(camera.toString()); }
        result.append(group);
    }
    return result;
}
QJsonValue sequenceMulticamOriginJson(const std::optional<SequenceMulticamOrigin>& origin)
{ return origin ? QJsonValue(QJsonObject{{"groupId", origin->groupId}, {"cameraId", origin->cameraId}}) : QJsonValue(QJsonValue::Null); }
std::optional<SequenceMulticamOrigin> readSequenceMulticamOrigin(const QJsonValue& value)
{
    if (value.isNull()) return std::nullopt;
    const auto row = object(value, {"groupId", "cameraId"});
    return SequenceMulticamOrigin{text(row, "groupId"), text(row, "cameraId")};
}
}
