#include "sequenceaudioautomationcodec.h"
#include <QJsonArray>
#include <stdexcept>

namespace sceneforge::project {
namespace {
void check(bool condition) { if (!condition) throw std::invalid_argument("声音自动化字段无效。"); }
QJsonObject object(const QJsonValue& value, const QStringList& keys)
{ check(value.isObject()); const auto result = value.toObject(); check(result.keys() == keys); return result; }
qint64 integer(const QJsonValue& value)
{
    check(value.isString()); const auto text = value.toString(); bool ok = false;
    const auto result = text.toLongLong(&ok); check(ok && QString::number(result) == text); return result;
}
QString interpolation(media::AudioEnvelopeInterpolation value)
{
    switch (value) {
    case media::AudioEnvelopeInterpolation::Linear: return "linear";
    case media::AudioEnvelopeInterpolation::Hold: return "hold";
    case media::AudioEnvelopeInterpolation::Smooth: return "smooth";
    }
    throw std::invalid_argument("声音自动化插值方式无效。");
}
QJsonObject curveJson(const media::AudioEnvelopeCurve& curve)
{
    QJsonArray keys;
    for (const auto& key : curve.keys) keys.append(QJsonObject{{"sample",QString::number(key.sample)},
        {"value",key.value},{"interpolation",interpolation(key.interpolation)}});
    return {{"value",curve.value},{"keys",keys}};
}
media::AudioEnvelopeCurve curve(const QJsonValue& value)
{
    const auto v = object(value,{"keys","value"}); check(v["value"].isDouble() && v["keys"].isArray());
    const auto keys = v["keys"].toArray(); check(keys.size() <= 4096); media::AudioEnvelopeCurve result;
    result.value = v["value"].toDouble();
    for (const auto& item : keys) {
        const auto k = object(item,{"interpolation","sample","value"});
        check(k["value"].isDouble() && k["interpolation"].isString()); const auto mode = k["interpolation"].toString();
        check(mode == "linear" || mode == "hold" || mode == "smooth");
        result.keys.push_back({integer(k["sample"]),k["value"].toDouble(), mode == "hold" ? media::AudioEnvelopeInterpolation::Hold
            : mode == "smooth" ? media::AudioEnvelopeInterpolation::Smooth : media::AudioEnvelopeInterpolation::Linear});
    }
    return result;
}
QJsonValue fadeJson(const std::optional<media::AudioFadeRange>& fade)
{
    return fade ? QJsonValue(QJsonObject{{"firstSample",QString::number(fade->firstSample)},
        {"endSample",QString::number(fade->endSample)}}) : QJsonValue(QJsonValue::Null);
}
std::optional<media::AudioFadeRange> fade(const QJsonValue& value)
{
    if (value.isNull()) return {};
    const auto v = object(value,{"endSample","firstSample"});
    return media::AudioFadeRange{integer(v["firstSample"]),integer(v["endSample"])};
}
}
QJsonObject audioEnvelopeJson(const media::AudioEnvelope& envelope)
{
    return {{"enabled",envelope.enabled},{"offsetSamples",QString::number(envelope.offsetSamples)},
        {"gainDb",curveJson(envelope.gainDb)},{"balance",curveJson(envelope.balance)},
        {"fadeIn",fadeJson(envelope.fadeIn)},{"fadeOut",fadeJson(envelope.fadeOut)}};
}
media::AudioEnvelope readAudioEnvelope(const QJsonValue& value)
{
    const auto v = object(value,{"balance","enabled","fadeIn","fadeOut","gainDb","offsetSamples"});
    check(v["enabled"].isBool()); media::AudioEnvelope result;
    result.enabled = v["enabled"].toBool(); result.offsetSamples = integer(v["offsetSamples"]);
    result.gainDb = curve(v["gainDb"]); result.balance = curve(v["balance"]);
    result.fadeIn = fade(v["fadeIn"]); result.fadeOut = fade(v["fadeOut"]);
    std::string error; if (!media::validateAudioEnvelope(result,&error)) throw std::invalid_argument(error);
    return result;
}
QJsonObject sequenceAudioAutomationJson(const SequenceAudioAutomation& automation)
{
    return {{"sourceAnchor",QJsonObject{{"numerator",QString::number(automation.sourceAnchor.numerator)},
        {"denominator",QString::number(automation.sourceAnchor.denominator)}}},{"envelope",audioEnvelopeJson(automation.envelope)}};
}
SequenceAudioAutomation readSequenceAudioAutomation(const QJsonValue& value)
{
    const auto v = object(value,{"envelope","sourceAnchor"}); const auto a = object(v["sourceAnchor"],{"denominator","numerator"});
    SequenceAudioAutomation result{{integer(a["numerator"]),integer(a["denominator"])},readAudioEnvelope(v["envelope"])};
    check(media::validFrameBoundary(result.sourceAnchor)); return result;
}
} // 命名空间 sceneforge::project
