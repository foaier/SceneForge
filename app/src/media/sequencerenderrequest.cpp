#include "sequencerenderrequest.h"
#include <QJsonDocument>
#include <algorithm>
#include <cmath>
#include <limits>

namespace sceneforge::media {
namespace {
bool fail(QString* error) { if (error) *error = QStringLiteral("序列渲染请求或回执的字段、范围、身份无效。"); return false; }
bool integer(const QJsonValue& value, qint64 minimum, qint64 maximum)
{
    const auto number = value.toDouble(std::numeric_limits<double>::quiet_NaN());
    return value.isDouble() && number >= minimum && number <= maximum && number == double(value.toInteger(minimum - 1));
}
bool validRange(const SequenceRenderRequest& request)
{
    const int channels = request.snapshot.sequence.channels;
    return (channels == 1 || channels == 2)
        && request.firstSample >= 0 && request.endSample > request.firstSample && request.endSample <= 86400LL * 48000
        && request.maximumBytes > 0 && request.maximumBytes <= 2LL * 1024 * 1024 * 1024
        && request.endSample - request.firstSample <= request.maximumBytes / (channels * 2);
}
bool sha(const QString& value)
{
    return value.size() == 64 && std::all_of(value.cbegin(), value.cend(), [](QChar c) {
        return (c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'f');
    });
}
}
bool encodeSequenceRenderRequest(const SequenceRenderRequest& request, QByteArray* output, QString* error)
{
    if (error) error->clear();
    if (!output || !validRange(request)) return fail(error);
    QByteArray snapshot;
    if (!encodeSequenceRenderSnapshot(request.snapshot, &snapshot, error)) return false;
    const auto bytes = QJsonDocument(QJsonObject{{"formatVersion", 1}, {"snapshot", QJsonDocument::fromJson(snapshot).object()},
        {"firstSample", request.firstSample}, {"endSample", request.endSample}, {"maximumBytes", request.maximumBytes}}).toJson(QJsonDocument::Compact);
    if (bytes.size() > maximumSequenceRequestBytes) return fail(error);
    *output = bytes; return true;
}
bool decodeSequenceRenderRequest(const QByteArray& bytes, SequenceRenderRequest* output, QString* error)
{
    if (error) error->clear();
    if (!output || bytes.isEmpty() || bytes.size() > maximumSequenceRequestBytes) return fail(error);
    QJsonParseError parse; const auto document = QJsonDocument::fromJson(bytes, &parse);
    if (parse.error != QJsonParseError::NoError || !document.isObject()) return fail(error);
    const auto object = document.object();
    if (object.size() != 5 || object["formatVersion"] != QJsonValue(1) || !object["snapshot"].isObject()
        || !integer(object["firstSample"], 0, 86400LL * 48000) || !integer(object["endSample"], 1, 86400LL * 48000)
        || !integer(object["maximumBytes"], 1, 2LL * 1024 * 1024 * 1024)) return fail(error);
    SequenceRenderRequest result;
    result.firstSample = object["firstSample"].toInteger(); result.endSample = object["endSample"].toInteger();
    result.maximumBytes = object["maximumBytes"].toInteger();
    if (!decodeSequenceRenderSnapshot(QJsonDocument(object["snapshot"].toObject()).toJson(QJsonDocument::Compact), &result.snapshot, error)) return false;
    if (!validRange(result)) return fail(error);
    *output = std::move(result); return true;
}
QJsonObject sequenceMixReceiptJson(const SequenceMixReceipt& r, const QByteArray& requestSha256)
{
    return {{"requestSha256", QString::fromLatin1(requestSha256.toHex())}, {"firstSample", r.firstSample}, {"sampleCount", r.sampleCount},
        {"byteCount", r.byteCount}, {"clippedSamples", r.clippedSamples}, {"peak", r.peak}, {"sha256", r.sha256}};
}
bool readSequenceMixReceipt(const QJsonObject& object, const SequenceRenderRequest& request,
    const QByteArray& requestSha256, SequenceMixReceipt* output, QString* error)
{
    if (error) error->clear();
    const auto count = request.endSample - request.firstSample;
    const auto channels = request.snapshot.sequence.channels;
    if (!output || !validRange(request) || requestSha256.size() != 32 || object.size() != 7
        || object["requestSha256"] != QJsonValue(QString::fromLatin1(requestSha256.toHex()))
        || object["firstSample"] != QJsonValue(request.firstSample) || object["sampleCount"] != QJsonValue(count)
        || object["byteCount"] != QJsonValue(count * channels * 2) || !integer(object["clippedSamples"], 0, count * channels)
        || !object["peak"].isDouble() || !std::isfinite(object["peak"].toDouble()) || object["peak"].toDouble() < 0
        || !object["sha256"].isString() || !sha(object["sha256"].toString())) return fail(error);
    *output = {request.firstSample, count, count * channels * 2, object["clippedSamples"].toInteger(), object["peak"].toDouble(), object["sha256"].toString()};
    return true;
}
} // 命名空间 sceneforge::media
