#include "sequencewindowcodec.h"
#include <QJsonObject>
#include <cmath>
#include <stdexcept>

namespace sceneforge::project {
namespace {
void check(bool ok) { if (!ok) throw std::invalid_argument("invalid playback window JSON"); }
QJsonObject object(const QJsonValue& value, std::initializer_list<const char*> names)
{
    check(value.isObject()); const auto result = value.toObject(); check(result.size() == qsizetype(names.size()));
    for (const auto* name : names) check(result.contains(QLatin1String(name))); return result;
}
qint64 integer(const QJsonValue& value, qint64 maximum)
{
    check(value.isDouble()); const auto number = value.toDouble();
    check(std::isfinite(number) && number >= 0 && number <= maximum && std::floor(number) == number); return qint64(number);
}
qint64 exact(const QJsonValue& value)
{
    check(value.isString()); bool ok = false; const auto result = value.toString().toLongLong(&ok);
    check(ok && QString::number(result) == value.toString()); return result;
}
QJsonObject boundaryJson(media::FrameBoundary value)
{ return {{"numerator", QString::number(value.numerator)}, {"denominator", QString::number(value.denominator)}}; }
media::FrameBoundary readBoundary(const QJsonValue& value)
{
    const auto objectValue = object(value, {"numerator", "denominator"});
    return {exact(objectValue["numerator"]), exact(objectValue["denominator"])};
}
}
QJsonValue videoWindowJson(const std::optional<SequenceVideoWindow>& window, int version)
{
    if (!window) return QJsonValue(QJsonValue::Null);
    const auto& w = *window;
    QJsonObject result{{"origin", boundaryJson(w.origin.start)}, {"durationFrames", w.origin.durationFrames},
        {"durationRate", QJsonObject{{"numerator", w.origin.durationRate.numerator}, {"denominator", w.origin.durationRate.denominator}}},
        {"first", boundaryJson(w.first)}, {"last", boundaryJson(w.last)}};
    if (version >= 13) result.insert("sourceHandles", w.sourceHandles);
    return result;
}
QJsonValue audioWindowJson(const std::optional<SequenceAudioWindow>& window, int version)
{
    if (!window) return QJsonValue(QJsonValue::Null);
    if (version >= 13) return QJsonObject{{"first", QString::number(window->first)}, {"last", QString::number(window->last)}, {"sourceHandles", window->sourceHandles}};
    return QJsonObject{{"first", window->first}, {"last", window->last}};
}
std::optional<SequenceVideoWindow> readVideoWindowJson(const QJsonValue& value, int version)
{
    if (value.isNull()) return std::nullopt;
    const auto w = version >= 13 ? object(value, {"origin", "durationFrames", "durationRate", "first", "last", "sourceHandles"})
        : object(value, {"origin", "durationFrames", "durationRate", "first", "last"});
    check(version < 13 || w["sourceHandles"].isBool());
    const auto rate = object(w["durationRate"], {"numerator", "denominator"});
    return SequenceVideoWindow{{readBoundary(w["origin"]), {int(integer(rate["numerator"], 240240)), int(integer(rate["denominator"], 1001))},
        integer(w["durationFrames"], 86400LL * 240)}, readBoundary(w["first"]), readBoundary(w["last"]), version >= 13 && w["sourceHandles"].toBool()};
}
std::optional<SequenceAudioWindow> readAudioWindowJson(const QJsonValue& value, int version)
{
    if (value.isNull()) return std::nullopt;
    if (version >= 13) {
        const auto w = object(value, {"first", "last", "sourceHandles"}); check(w["sourceHandles"].isBool());
        return SequenceAudioWindow{exact(w["first"]), exact(w["last"]), w["sourceHandles"].toBool()};
    }
    const auto w = object(value, {"first", "last"});
    return SequenceAudioWindow{integer(w["first"], 86400LL * 48000), integer(w["last"], 86400LL * 48000)};
}
}
