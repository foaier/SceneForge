#include "sequencemotionrequest.h"
#include "sequencepicture.h"
#include "sequencerenderrequest.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace sceneforge::media {
namespace {
void check(bool value) { if (!value) throw std::runtime_error("invalid motion contract"); }
QJsonObject object(const QJsonValue& value, const QStringList& fields)
{ check(value.isObject()); const auto result = value.toObject(); check(result.keys() == fields); return result; }
double number(const QJsonValue& value)
{ check(value.isDouble() && std::isfinite(value.toDouble())); return value.toDouble(); }
qint64 integer(const QJsonValue& value, qint64 minimum, qint64 maximum)
{ const auto result = number(value); check(result >= minimum && result <= maximum && std::floor(result) == result); return qint64(result); }
QJsonArray regionJson(const QRectF& r) { return {r.x(),r.y(),r.width(),r.height()}; }
QRectF region(const QJsonValue& value)
{ check(value.isArray()); const auto a = value.toArray(); check(a.size() == 4); return {number(a[0]),number(a[1]),number(a[2]),number(a[3])}; }
QString kind(FrameMotionKind value) { return value == FrameMotionKind::region ? "region" : "camera"; }
bool validRegion(const QRectF& r)
{ return std::isfinite(r.x()) && std::isfinite(r.y()) && std::isfinite(r.width()) && std::isfinite(r.height())
    && r.x() >= 0 && r.y() >= 0 && r.width() > 0 && r.height() > 0 && r.right() <= 1 && r.bottom() <= 1; }
bool validateResult(const SequenceMotionResult& result, const SequenceMotionRequest& request)
{
    const auto& clip = request.snapshot.sequence.videoTracks[0].clips[0];
    return validateFrameMotionResult(result,request.settings,request.displaySize,clip.sourceIn,clip.sourceOut,nullptr);
}
}
bool validateSequenceMotionRequest(const SequenceMotionRequest& request, QString* error)
{
    if (error) error->clear();
    const auto fail = [&] { if (error) *error = QStringLiteral("运动分析须使用单片段原素材帧范围、已核验原件及有界等比分析画面。"); return false; };
    if (!validateSequenceRenderSnapshot(request.snapshot, error)) return false;
    const auto& sequence = request.snapshot.sequence;
    const auto size = request.displaySize;
    if (sequence.videoTracks.size() != 1 || !sequence.videoTracks[0].visible || sequence.videoTracks[0].clips.size() != 1
        || !sequence.audioTracks.isEmpty() || !sequence.graphicTracks.isEmpty() || !sequence.subtitleBindings.isEmpty()
        || request.snapshot.sources.size() != 1 || request.snapshot.sources[0].proxy || !request.snapshot.images.isEmpty()
        || size.width() < 32 || size.height() < 32 || size.width() > 1280 || size.height() > 1280
        || qint64(size.width()) * size.height() > 1280LL * 720
        || size != scaledSequenceDisplaySize({sequence.width, sequence.height}, std::max(size.width(), size.height()))) return fail();
    const auto& clip = sequence.videoTracks[0].clips[0];
    if (clip.startFrame != 0 || clip.timelineFrames != 0 || clip.timing || clip.window || clip.retime || clip.multicam
        || sequence.frameRate != clip.sourceRate || clip.sourceOut - clip.sourceIn < 2 || clip.sourceOut - clip.sourceIn > maximumMotionAnalysisFrames
        || (request.settings.kind != FrameMotionKind::region && request.settings.kind != FrameMotionKind::camera)
        || (request.settings.kind == FrameMotionKind::region && !validRegion(request.settings.region))
        || (request.settings.kind == FrameMotionKind::camera && request.settings.region != QRectF{})) return fail();
    return true;
}
bool encodeSequenceMotionRequest(const SequenceMotionRequest& request, QByteArray* output, QString* error)
{
    if (!output || !validateSequenceMotionRequest(request, error)) return false;
    QByteArray snapshot; if (!encodeSequenceRenderSnapshot(request.snapshot, &snapshot, error)) return false;
    const QJsonObject json{{"formatVersion",1}, {"algorithm",sequenceMotionAlgorithm(request.settings.kind)}, {"snapshot",QJsonDocument::fromJson(snapshot).object()},
        {"width",request.displaySize.width()}, {"height",request.displaySize.height()}, {"kind",kind(request.settings.kind)}, {"region",regionJson(request.settings.region)}};
    const auto bytes = QJsonDocument(json).toJson(QJsonDocument::Compact);
    if (bytes.size() > maximumSequenceRequestBytes) { if (error) *error = QStringLiteral("运动分析请求超出大小上限。"); return false; }
    *output = bytes; return true;
}
bool decodeSequenceMotionRequest(const QByteArray& bytes, SequenceMotionRequest* output, QString* error)
{
    if (error) error->clear();
    try {
        check(output && !bytes.isEmpty() && bytes.size() <= maximumSequenceRequestBytes);
        QJsonParseError parse; const auto document = QJsonDocument::fromJson(bytes, &parse);
        check(parse.error == QJsonParseError::NoError && document.isObject());
        const auto json = object(document.object(), {"algorithm","formatVersion","height","kind","region","snapshot","width"});
        check(json["formatVersion"] == QJsonValue(1) && json["snapshot"].isObject() && (json["kind"] == "region" || json["kind"] == "camera"));
        SequenceMotionRequest result;
        result.displaySize = {int(integer(json["width"],32,1280)),int(integer(json["height"],32,1280))};
        result.settings = {json["kind"] == "region" ? FrameMotionKind::region : FrameMotionKind::camera, region(json["region"])};
        check(json["algorithm"] == sequenceMotionAlgorithm(result.settings.kind));
        if (!decodeSequenceRenderSnapshot(QJsonDocument(json["snapshot"].toObject()).toJson(QJsonDocument::Compact), &result.snapshot, error)
            || !validateSequenceMotionRequest(result, error)) return false;
        *output = std::move(result); return true;
    } catch (const std::exception&) { if (error) *error = QStringLiteral("运动分析请求字段、版本或范围无效。"); return false; }
}
bool encodeSequenceMotionResult(const SequenceMotionResult& result, const SequenceMotionRequest& request,
    const QByteArray& requestSha256, QByteArray* output, QString* error)
{
    if (error) error->clear();
    if (!output || requestSha256.size() != 32 || !validateSequenceMotionRequest(request, error) || !validateResult(result, request)) {
        if (error && error->isEmpty()) *error = QStringLiteral("运动分析结果与请求范围或状态不符。");
        return false;
    }
    QJsonArray observations;
    for (const auto& item : result.observations) {
        QJsonArray transform; for (const auto value : item.transform) transform.append(value);
        observations.append(QJsonObject{{"frame",item.sourceFrame},{"located",item.located},{"region",regionJson(item.region)},
            {"transform",transform},{"evidencePoints",item.evidencePoints},{"confidence",item.confidence},{"reason",item.reason}});
    }
    const auto bytes = QJsonDocument(QJsonObject{{"formatVersion",1},{"requestSha256",QString::fromLatin1(requestSha256.toHex())},
        {"algorithm",result.algorithm},{"complete",result.complete},{"observations",observations}}).toJson(QJsonDocument::Compact);
    if (bytes.size() > maximumMotionResultBytes) { if (error) *error = QStringLiteral("运动分析结果超出保存上限。"); return false; }
    *output = bytes; return true;
}
bool decodeSequenceMotionResult(const QByteArray& bytes, const SequenceMotionRequest& request,
    const QByteArray& requestSha256, SequenceMotionResult* output, QString* error)
{
    if (error) error->clear();
    try {
        check(output && !bytes.isEmpty() && bytes.size() <= maximumMotionResultBytes && requestSha256.size() == 32);
        if (!validateSequenceMotionRequest(request, error)) return false;
        QJsonParseError parse; const auto document = QJsonDocument::fromJson(bytes, &parse);
        check(parse.error == QJsonParseError::NoError && document.isObject());
        const auto json = object(document.object(), {"algorithm","complete","formatVersion","observations","requestSha256"});
        check(json["formatVersion"] == QJsonValue(1) && json["requestSha256"] == QString::fromLatin1(requestSha256.toHex())
            && json["complete"].isBool() && json["observations"].isArray() && json["observations"].toArray().size() <= maximumMotionAnalysisFrames);
        SequenceMotionResult result; result.complete = json["complete"].toBool(); result.algorithm = json["algorithm"].toString();
        for (const auto& value : json["observations"].toArray()) {
            const auto item = object(value, {"confidence","evidencePoints","frame","located","reason","region","transform"});
            check(item["located"].isBool() && item["reason"].isString() && item["transform"].isArray() && item["transform"].toArray().size() == 6);
            FrameMotionObservation observation; observation.sourceFrame = integer(item["frame"],0,86400LL*240-1);
            observation.located = item["located"].toBool(); observation.region = region(item["region"]); observation.reason = item["reason"].toString();
            observation.evidencePoints = int(integer(item["evidencePoints"],0,500)); observation.confidence = number(item["confidence"]);
            const auto transform = item["transform"].toArray(); for (int i = 0; i < 6; ++i) observation.transform[i] = number(transform[i]);
            result.observations.append(std::move(observation));
        }
        check(validateResult(result, request)); *output = std::move(result); return true;
    } catch (const std::exception&) { if (error) *error = QStringLiteral("运动分析结果身份、字段、完整性或丢失状态无效。"); return false; }
}
} // 命名空间 sceneforge::media
