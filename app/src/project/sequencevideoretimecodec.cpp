#include "sequencevideoretimecodec.h"
#include <QJsonObject>
#include <cmath>
#include <stdexcept>

namespace sceneforge::project {
namespace {
void check(bool ok) { if (!ok) throw std::invalid_argument("视频变速字段无效。"); }
qint64 integer(const QJsonValue& value, qint64 minimum, qint64 maximum)
{
    check(value.isDouble()); const auto number = value.toDouble();
    check(std::isfinite(number) && number >= minimum && number <= maximum && std::floor(number) == number);
    return qint64(number);
}
}
QJsonValue sequenceVideoRetimeJson(const std::optional<SequenceVideoRetime>& retime)
{
    if (!retime) return QJsonValue(QJsonValue::Null);
    return QJsonObject{{"numerator", retime->speed.numerator}, {"denominator", retime->speed.denominator},
        {"reverse", retime->reverse}, {"freezeFrame", retime->freezeFrame}};
}
std::optional<SequenceVideoRetime> readSequenceVideoRetime(const QJsonValue& value)
{
    if (value.isNull()) return std::nullopt;
    check(value.isObject()); const auto object = value.toObject();
    check(object.size() == 4 && object["reverse"].isBool());
    SequenceVideoRetime result{{int(integer(object["numerator"], 1, 1000)), int(integer(object["denominator"], 1, 1000))},
        object["reverse"].toBool(), integer(object["freezeFrame"], -1, 86400LL * 240 - 1)};
    check(media::validPlaybackSpeed(result.speed)); return result;
}
} // 命名空间 sceneforge::project
