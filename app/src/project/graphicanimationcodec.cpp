#include "graphicanimationcodec.h"
#include <QJsonArray>
#include <cmath>
#include <stdexcept>

namespace sceneforge::project {
namespace {
void check(bool ok) { if (!ok) throw std::invalid_argument("图形动画字段、时间或参数无效。"); }
QJsonObject object(const QJsonValue& value, QStringList keys)
{
    check(value.isObject()); keys.sort(); const auto result = value.toObject();
    check(result.keys() == keys); return result;
}
QJsonObject timeJson(media::FrameBoundary time)
{ return {{"numerator",QString::number(time.numerator)},{"denominator",QString::number(time.denominator)}}; }
media::FrameBoundary readTime(const QJsonValue& value)
{
    const auto data = object(value,{"numerator","denominator"});
    const auto integer = [&](const char* key) {
        check(data[key].isString()); const auto text = data[key].toString(); bool ok = false;
        const auto number = text.toLongLong(&ok); check(ok && QString::number(number) == text); return number;
    };
    return {integer("numerator"),integer("denominator")};
}
double number(const QJsonValue& value)
{ check(value.isDouble() && std::isfinite(value.toDouble())); return value.toDouble(); }
}
QJsonObject graphicAnimationJson(const GraphicAnimation& animation)
{
    QJsonObject parameters;
    for (auto it = animation.parameters.cbegin(); it != animation.parameters.cend(); ++it) {
        QJsonArray keys;
        for (const auto& key : it->keys)
            keys.append(QJsonObject{{"time",timeJson(key.time)},{"value",key.value},{"interpolation",key.interpolation}});
        parameters.insert(it.key(),QJsonObject{{"value",it->value},{"keys",keys}});
    }
    return {{"enabled",animation.enabled},{"offset",timeJson(animation.offset)},{"parameters",parameters}};
}
GraphicAnimation readGraphicAnimation(const QJsonValue& value)
{
    const auto data = object(value,{"enabled","offset","parameters"}); check(data["enabled"].isBool());
    GraphicAnimation result; result.enabled = data["enabled"].toBool(); result.offset = readTime(data["offset"]);
    const auto parameters = object(data["parameters"],graphicAnimationParameterSpecs().keys());
    for (auto it = parameters.begin(); it != parameters.end(); ++it) {
        const auto curve = object(it.value(),{"value","keys"});
        check(curve["keys"].isArray() && curve["keys"].toArray().size() <= 512);
        GraphicAnimationCurve decoded; decoded.value = number(curve["value"]);
        for (const auto& item : curve["keys"].toArray()) {
            const auto key = object(item,{"time","value","interpolation"}); check(key["interpolation"].isString());
            decoded.keys.append({readTime(key["time"]),number(key["value"]),key["interpolation"].toString()});
        }
        result.parameters.insert(it.key(),decoded);
    }
    QString error;
    if (!validateGraphicAnimation(result,&error)) throw std::invalid_argument(error.toStdString());
    return result;
}
}
