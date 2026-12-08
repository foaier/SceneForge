#include "sequencesynccodec.h"
#include <QJsonObject>
#include <stdexcept>

namespace sceneforge::project {
namespace {
void check(bool condition) { if (!condition) throw std::invalid_argument("invalid synchronization JSON"); }
QJsonObject object(const QJsonValue& value, std::initializer_list<const char*> names)
{
    check(value.isObject()); const auto result = value.toObject(); check(result.size() == qsizetype(names.size()));
    for (const auto* name : names) check(result.contains(QLatin1String(name))); return result;
}
QString text(const QJsonValue& value) { check(value.isString()); return value.toString(); }
qint64 integer(const QJsonValue& value)
{
    const auto string = text(value); bool ok = false; const auto number = string.toLongLong(&ok);
    check(ok && QString::number(number) == string); return number;
}
QJsonObject boundary(media::FrameBoundary value)
{ return {{"numerator", QString::number(value.numerator)}, {"denominator", QString::number(value.denominator)}}; }
media::FrameBoundary readBoundary(const QJsonValue& value)
{
    const auto v = object(value, {"numerator", "denominator"}); return {integer(v["numerator"]), integer(v["denominator"])};
}
}
QJsonArray sequenceSyncJson(const QList<SequenceSyncGroup>& groups)
{
    QJsonArray result;
    for (const auto& group : groups) {
        QJsonArray members;
        for (const auto& member : group.members) members.append(QJsonObject{{"contentId", member.contentId}, {"sourceKey", member.sourceKey},
            {"timeline", boundary(member.point.timeline)}, {"source", boundary(member.point.source)}});
        result.append(QJsonObject{{"id", group.id}, {"name", group.name}, {"referenceId", group.referenceId}, {"linked", group.linked}, {"members", members}});
    }
    return result;
}
QList<SequenceSyncGroup> readSequenceSyncJson(const QJsonValue& value)
{
    check(value.isArray() && value.toArray().size() <= 2000); QList<SequenceSyncGroup> groups; qsizetype count = 0;
    for (const auto& item : value.toArray()) {
        const auto v = object(item, {"id", "name", "referenceId", "linked", "members"});
        check(v["linked"].isBool() && v["members"].isArray());
        SequenceSyncGroup group{text(v["id"]), text(v["name"]), text(v["referenceId"]), v["linked"].toBool(), {}};
        for (const auto& entry : v["members"].toArray()) {
            check(++count <= 20000); const auto m = object(entry, {"contentId", "sourceKey", "timeline", "source"});
            group.members.append({text(m["contentId"]), text(m["sourceKey"]), {readBoundary(m["timeline"]), readBoundary(m["source"])}});
        }
        groups.append(group);
    }
    return groups;
}
}
