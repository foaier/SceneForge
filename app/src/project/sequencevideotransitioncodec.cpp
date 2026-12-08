#include "sequencevideotransitioncodec.h"

#include <QJsonObject>
#include <QSet>
#include <stdexcept>

namespace sceneforge::project {
namespace {
void require(bool value) { if (!value) throw std::invalid_argument("画面转场的字段、类型或范围无效。"); }
QJsonObject object(const QJsonValue& value, QStringList keys)
{
    require(value.isObject()); const auto result = value.toObject(); keys.sort(); require(result.keys() == keys); return result;
}
QString text(const QJsonObject& value, const char* key) { require(value[key].isString()); return value[key].toString(); }
qint64 exact(const QJsonValue& value)
{
    require(value.isString()); bool ok = false; const auto number = value.toString().toLongLong(&ok);
    require(ok && QString::number(number) == value.toString()); return number;
}
QJsonObject boundary(media::FrameBoundary value)
{ return {{"numerator", QString::number(value.numerator)}, {"denominator", QString::number(value.denominator)}}; }
media::FrameBoundary boundary(const QJsonValue& value)
{
    const auto row = object(value, {"numerator", "denominator"});
    return {exact(row["numerator"]), exact(row["denominator"])};
}
}

QJsonArray sequenceVideoTransitionsJson(const QList<SequenceVideoTransition>& transitions)
{
    QJsonArray result;
    for (const auto& value : transitions) result.append(QJsonObject{
        {"id", value.id}, {"name", value.name}, {"kind", value.kind}, {"enabled", value.enabled},
        {"leftClipId", value.leftClipId}, {"rightClipId", value.rightClipId},
        {"before", boundary(value.before)}, {"after", boundary(value.after)}});
    return result;
}
QList<SequenceVideoTransition> readSequenceVideoTransitions(const QJsonValue& value)
{
    require(value.isArray() && value.toArray().size() <= 256);
    QList<SequenceVideoTransition> result; QSet<QString> ids;
    for (const auto& item : value.toArray()) {
        const auto row = object(item, {"id", "name", "kind", "enabled", "leftClipId", "rightClipId", "before", "after"});
        require(row["enabled"].isBool());
        SequenceVideoTransition entry{text(row, "id"), text(row, "name"), text(row, "kind"), row["enabled"].toBool(),
            text(row, "leftClipId"), text(row, "rightClipId"), boundary(row["before"]), boundary(row["after"])};
        QString error; require(validateSequenceTransitionMetadata(entry, &error) && !ids.contains(entry.id));
        ids.insert(entry.id); result.append(std::move(entry));
    }
    return result;
}

} // 命名空间 sceneforge::project
