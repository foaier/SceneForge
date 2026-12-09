#include "sequenceaudioeffect.h"
#include <QSet>
#include <QUuid>
#include <cmath>
#include <limits>

namespace sceneforge::project {
QMap<QString, SequenceAudioEffectParameter> sequenceAudioEffectParameters(const QString& kind)
{
    if (kind == "eqLow" || kind == "eqHigh") return {{"frequency", {kind == "eqLow" ? 120.0 : 4000.0, 20, 20000}}, {"gainDb", {0, -18, 18}}};
    if (kind == "compressor") return {{"thresholdDb", {-18, -48, 0}}, {"ratio", {3, 1, 20}}, {"attackMs", {20, .1, 200}}, {"releaseMs", {150, 10, 2000}}};
    if (kind == "denoise") return {{"noiseFloorDb", {-35, -80, -20}}};
    if (kind == "reverb") return {{"inGain", {.7, 0, 1}}, {"outGain", {.8, 0, 1}}, {"delayMs", {60, 1, 1000}}, {"decay", {.25, 0, 1}}};
    if (kind == "limiter") return {{"limit", {.95, .0625, 1}},
        {"attackMs", {5, .1, 80}}, {"releaseMs", {50, 1, 8000}}};
    return {};
}

SequenceAudioEffect defaultSequenceAudioEffect(const QString& kind, const QString& id)
{
    SequenceAudioEffect result{id, kind, true, {}};
    const auto specs = sequenceAudioEffectParameters(kind);
    for (auto it = specs.cbegin(); it != specs.cend(); ++it) result.parameters.insert(it.key(), it->initial);
    return result;
}

bool validateSequenceAudioEffects(const QList<SequenceAudioEffect>& effects, QString* error)
{
    if (error) error->clear();
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    if (effects.size() > 16) return fail(QStringLiteral("每条声音轨最多 16 个处理器。"));
    QSet<QString> ids;
    for (const auto& effect : effects) {
        const auto id = QUuid::fromString(effect.id);
        const auto specs = sequenceAudioEffectParameters(effect.kind);
        if (id.isNull() || id.toString(QUuid::WithoutBraces) != effect.id || ids.contains(effect.id)
            || specs.isEmpty() || effect.parameters.keys() != specs.keys())
            return fail(QStringLiteral("声音处理器的身份、类型或参数字段无效。"));
        ids.insert(effect.id);
        for (auto it = specs.cbegin(); it != specs.cend(); ++it) {
            const auto value = effect.parameters.value(it.key(), std::numeric_limits<double>::quiet_NaN());
            if (!std::isfinite(value) || value < it->minimum || value > it->maximum)
                return fail(QStringLiteral("声音处理器参数超出允许范围。"));
        }
    }
    return true;
}
}
