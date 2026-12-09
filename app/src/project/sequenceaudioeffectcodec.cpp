#include "sequenceaudioeffectcodec.h"
#include <QJsonObject>
#include <cmath>
#include <stdexcept>

namespace sceneforge::project {
namespace {
void check(bool value, const QString& message = QStringLiteral("声音处理器字段无效。"))
{ if (!value) throw std::invalid_argument(message.toStdString()); }
QJsonObject object(const QJsonValue& value, QStringList keys)
{
    check(value.isObject()); auto result = value.toObject(); keys.sort(); check(result.keys() == keys); return result;
}
}
QJsonArray sequenceAudioEffectsJson(const QList<SequenceAudioEffect>& effects)
{
    QJsonArray result;
    for (const auto& effect : effects) {
        QJsonObject parameters;
        for (auto it = effect.parameters.cbegin(); it != effect.parameters.cend(); ++it) parameters.insert(it.key(), it.value());
        result.append(QJsonObject{{"id", effect.id}, {"kind", effect.kind}, {"enabled", effect.enabled}, {"parameters", parameters}});
    }
    return result;
}
QList<SequenceAudioEffect> readSequenceAudioEffects(const QJsonValue& value, int sourceFormatVersion)
{
    check(value.isArray() && value.toArray().size() <= 16);
    QList<SequenceAudioEffect> result;
    for (const auto& entry : value.toArray()) {
        const auto item = object(entry, {"enabled", "id", "kind", "parameters"});
        check(item["id"].isString() && item["kind"].isString() && item["enabled"].isBool());
        SequenceAudioEffect effect{item["id"].toString(), item["kind"].toString(), item["enabled"].toBool(), {}};
        const auto specs = sequenceAudioEffectParameters(effect.kind);
        auto parameters = item["parameters"].toObject();
        if (effect.kind == "limiter" && sourceFormatVersion <= 28) {
            check(item["parameters"].isObject());
            QStringList legacyKeys{"knee", "limit"}; legacyKeys.sort();
            check(parameters.keys() == legacyKeys, QStringLiteral("旧版限幅器参数字段无效：%1").arg(parameters.keys().join(',')));
            const auto defaults = defaultSequenceAudioEffect(effect.kind, effect.id);
            parameters.remove("knee");
            parameters.insert("attackMs", defaults.parameters.value("attackMs"));
            parameters.insert("releaseMs", defaults.parameters.value("releaseMs"));
        } else {
            check(!specs.isEmpty(), QStringLiteral("未知声音处理器类型：%1").arg(effect.kind));
            parameters = object(item["parameters"], specs.keys());
        }
        for (auto it = parameters.begin(); it != parameters.end(); ++it) {
            check(it.value().isDouble() && std::isfinite(it.value().toDouble()));
            effect.parameters.insert(it.key(), it.value().toDouble());
        }
        result.append(std::move(effect));
    }
    QString error; check(validateSequenceAudioEffects(result, &error), error);
    return result;
}
}
