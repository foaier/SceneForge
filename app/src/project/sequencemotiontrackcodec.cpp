#include "sequencemotiontrackcodec.h"
#include <QJsonArray>
#include <cmath>
#include <stdexcept>

namespace sceneforge::project {
namespace {
void check(bool ok) { if (!ok) throw std::invalid_argument("运动轨迹字段、版本或范围无效。"); }
QJsonObject object(const QJsonValue& value, const QStringList& keys)
{ check(value.isObject()); const auto result = value.toObject(); check(result.keys() == keys); return result; }
double number(const QJsonValue& v) { check(v.isDouble() && std::isfinite(v.toDouble())); return v.toDouble(); }
qint64 integer(const QJsonValue& v, qint64 maximum)
{ const auto n = number(v); check(n >= 0 && n <= maximum && std::floor(n) == n); return qint64(n); }
QJsonArray rectangle(const QRectF& r) { return {r.x(),r.y(),r.width(),r.height()}; }
QRectF rectangle(const QJsonValue& v)
{ check(v.isArray() && v.toArray().size() == 4); const auto a = v.toArray(); return {number(a[0]),number(a[1]),number(a[2]),number(a[3])}; }
}
QJsonObject sequenceMotionTrackJson(const SequenceMotionTrack& track)
{
    QJsonArray frames;
    for (const auto& sample : track.result.observations) {
        QJsonArray transform; for (const auto value : sample.transform) transform.append(value);
        frames.append(QJsonObject{{"frame",sample.sourceFrame},{"located",sample.located},{"region",rectangle(sample.region)},
            {"transform",transform},{"evidencePoints",sample.evidencePoints},{"confidence",sample.confidence},{"reason",sample.reason}});
    }
    return {{"formatVersion",1},{"kind",track.settings.kind == media::FrameMotionKind::region ? "region" : "camera"},
        {"algorithm",track.result.algorithm},{"region",rectangle(track.settings.region)},{"width",track.analysisSize.width()},
        {"height",track.analysisSize.height()},{"firstFrame",track.firstFrame},{"endFrame",track.endFrame},{"inputDigest",track.inputDigest},
        {"complete",track.result.complete},{"observations",frames}};
}
SequenceMotionTrack readSequenceMotionTrack(const QJsonValue& value)
{
    const auto json = object(value,{"algorithm","complete","endFrame","firstFrame","formatVersion","height","inputDigest","kind","observations","region","width"});
    check(json["formatVersion"] == QJsonValue(1) && (json["kind"] == "region" || json["kind"] == "camera")
        && json["algorithm"].isString() && json["inputDigest"].isString() && json["complete"].isBool()
        && json["observations"].isArray() && json["observations"].toArray().size() <= 10000);
    SequenceMotionTrack track;
    track.settings = {json["kind"] == "region" ? media::FrameMotionKind::region : media::FrameMotionKind::camera,rectangle(json["region"])};
    track.analysisSize = {int(integer(json["width"],1280)),int(integer(json["height"],1280))};
    track.firstFrame = integer(json["firstFrame"],86400LL * 240); track.endFrame = integer(json["endFrame"],86400LL * 240);
    track.inputDigest = json["inputDigest"].toString(); track.result.algorithm = json["algorithm"].toString(); track.result.complete = json["complete"].toBool();
    for (const auto& entry : json["observations"].toArray()) {
        const auto item = object(entry,{"confidence","evidencePoints","frame","located","reason","region","transform"});
        check(item["located"].isBool() && item["reason"].isString() && item["transform"].isArray() && item["transform"].toArray().size() == 6);
        media::FrameMotionObservation sample; sample.sourceFrame = integer(item["frame"],86400LL * 240);
        sample.located = item["located"].toBool(); sample.region = rectangle(item["region"]); sample.reason = item["reason"].toString();
        sample.evidencePoints = int(integer(item["evidencePoints"],500)); sample.confidence = number(item["confidence"]);
        const auto values = item["transform"].toArray(); for (int index = 0; index < 6; ++index) sample.transform[index] = number(values[index]);
        track.result.observations.append(sample);
    }
    QString error; check(validateSequenceMotionTrack(track,86400LL * 240,&error)); return track;
}
}
