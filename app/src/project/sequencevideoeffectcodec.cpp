#include "sequencevideoeffectcodec.h"
#include "sequencevideomaskcodec.h"
#include "sequencemotiontrackcodec.h"
#include <QJsonObject>
#include <cmath>
#include <stdexcept>

namespace sceneforge::project {
namespace {
void check(bool valid) { if (!valid) throw std::invalid_argument("画面效果字段不完整、类型不符或超过范围。"); }
QJsonObject object(const QJsonValue& value, QStringList keys)
{
    check(value.isObject()); auto result = value.toObject(); keys.sort(); check(result.keys() == keys); return result;
}
double number(const QJsonValue& value) { check(value.isDouble() && std::isfinite(value.toDouble())); return value.toDouble(); }
qint64 frame(const QJsonValue& value)
{
    const auto result = number(value); check(result >= 0 && result <= 86400LL * 240 && std::floor(result) == result); return qint64(result);
}
QString string(const QJsonValue& value) { check(value.isString()); return value.toString(); }
}
QJsonArray sequenceVideoEffectsJson(const QList<SequenceVideoEffect>& effects)
{
    QJsonArray result;
    for (const auto& effect : effects) {
        QJsonObject parameters;
        for (auto it = effect.parameters.begin(); it != effect.parameters.end(); ++it) {
            QJsonArray keys;
            for (const auto& key : it->keys) keys.append(QJsonObject{{"frame", key.frame}, {"value", key.value}, {"interpolation", key.interpolation}});
            parameters.insert(it.key(), QJsonObject{{"value", it->value}, {"keys", keys}});
        }
        QJsonObject item{{"id", effect.id}, {"name", effect.name}, {"kind", effect.kind}, {"enabled", effect.enabled},
            {"firstFrame", effect.firstFrame}, {"endFrame", effect.endFrame}, {"mode", effect.mode}, {"parameters", parameters}};
        if (effect.mask) item.insert("mask", sequenceVideoMaskJson(*effect.mask));
        if (effect.kind == "stabilize" || effect.kind == "trackedMask")
            item.insert("motion",effect.motion ? QJsonValue(sequenceMotionTrackJson(*effect.motion)) : QJsonValue(QJsonValue::Null));
        result.append(item);
    }
    return result;
}
QList<SequenceVideoEffect> readSequenceVideoEffects(const QJsonValue& value)
{
    check(value.isArray() && value.toArray().size() <= 32); QList<SequenceVideoEffect> result; qsizetype count = 0;
    for (const auto& entry : value.toArray()) {
        QStringList fields{"id", "name", "kind", "enabled", "firstFrame", "endFrame", "mode", "parameters"};
        if (entry.toObject()["kind"] == "mask" || entry.toObject()["kind"] == "trackedMask") fields.append("mask");
        if (entry.toObject()["kind"] == "stabilize" || entry.toObject()["kind"] == "trackedMask") fields.append("motion");
        const auto item = object(entry, fields);
        SequenceVideoEffect effect;
        effect.id = string(item["id"]); effect.name = string(item["name"]); effect.kind = string(item["kind"]);
        check(item["enabled"].isBool()); effect.enabled = item["enabled"].toBool(); effect.mode = string(item["mode"]);
        effect.firstFrame = frame(item["firstFrame"]); effect.endFrame = frame(item["endFrame"]);
        if (effect.kind == "mask" || effect.kind == "trackedMask") { effect.mask = readSequenceVideoMask(item["mask"]); count += effect.mask->keys.size(); check(count <= 8192); }
        if ((effect.kind == "stabilize" || effect.kind == "trackedMask") && !item["motion"].isNull()) effect.motion = readSequenceMotionTrack(item["motion"]);
        const auto specs = sequenceEffectParameterSpecs(effect.kind); check(!specs.isEmpty());
        const auto parameters = object(item["parameters"], specs.keys());
        for (auto it = parameters.begin(); it != parameters.end(); ++it) {
            const auto parameter = object(it.value(), {"value", "keys"}); SequenceEffectCurve curve;
            curve.value = number(parameter["value"]); check(parameter["keys"].isArray());
            const auto keys = parameter["keys"].toArray(); count += keys.size(); check(keys.size() <= 512 && count <= 8192);
            for (const auto& point : keys) {
                const auto key = object(point, {"frame", "value", "interpolation"});
                curve.keys.append({frame(key["frame"]), number(key["value"]), string(key["interpolation"])});
            }
            effect.parameters.insert(it.key(), curve);
        }
        result.append(effect);
    }
    return result;
}
} // 命名空间 sceneforge::project
