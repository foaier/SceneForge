#include "sequencepicture.h"
#include "sequencerenderrequest.h"
#include "sequencemulticamview.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <algorithm>
#include <limits>

namespace sceneforge::media {
namespace {
bool fail(QString* error) { if (error) *error = QStringLiteral("序列画面请求或回执的字段、范围、身份无效。"); return false; }
bool integer(const QJsonValue& value, qint64 minimum, qint64 maximum)
{
    const auto number = value.toDouble(std::numeric_limits<double>::quiet_NaN());
    return value.isDouble() && number >= minimum && number <= maximum && number == double(value.toInteger(minimum - 1));
}
bool sha(const QString& value)
{
    return value.size() == 64 && std::all_of(value.cbegin(), value.cend(), [](QChar c) {
        return (c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'f');
    });
}
}
QSize sequencePictureSize(const SequencePictureRequest& r)
{ return r.displaySize == QSize{} ? QSize(r.snapshot.sequence.width, r.snapshot.sequence.height) : r.displaySize; }
QSize scaledSequenceDisplaySize(QSize original, int maximumDimension)
{
    if (original.width() < 16 || original.height() < 16 || original.width() > 8192 || original.height() > 8192
        || maximumDimension < 1 || maximumDimension > 8192) return {};
    const int originalLong = std::max(original.width(), original.height());
    const int targetLong = std::min(originalLong, maximumDimension);
    const auto scale = [&](int size) { return int(std::max<qint64>(1, (qint64(size) * targetLong + originalLong / 2) / originalLong)); };
    return {scale(original.width()), scale(original.height())};
}
bool validSequencePictureRange(const SequencePictureRequest& r)
{
    const auto& s = r.snapshot.sequence;
    const auto size = sequencePictureSize(r); const qint64 pixels = qint64(size.width()) * size.height();
    if (!r.multicamGroupId.isEmpty()) {
        SequenceMulticamView view;
        if (!resolveSequenceMulticamView(s, r.multicamGroupId, &view, nullptr)
            || r.firstFrame < view.firstFrame || r.endFrame > view.endFrame
            || !validSequenceMulticamDisplay(s, view, size)) return false;
    }
    return size.width() >= 1 && size.height() >= 1 && size.width() <= s.width && size.height() <= s.height
        && size.width() <= 8192 && size.height() <= 8192 && pixels <= 16LL * 1024 * 1024
        && size == scaledSequenceDisplaySize({s.width, s.height}, std::max(size.width(), size.height()))
        && r.firstFrame >= 0 && r.endFrame > r.firstFrame && r.endFrame <= 86400LL * 240
        && r.endFrame - r.firstFrame <= maximumSequencePictureFrames && r.maximumBytes > 0
        && r.maximumBytes <= maximumSequencePictureBytes && r.endFrame - r.firstFrame <= r.maximumBytes / (pixels * 8);
}
bool encodeSequencePictureRequest(const SequencePictureRequest& request, QByteArray* output, QString* error)
{
    if (error) error->clear();
    if (!output || !validSequencePictureRange(request)) return fail(error);
    QByteArray snapshot;
    if (!encodeSequenceRenderSnapshot(request.snapshot, &snapshot, error)) return false;
    const auto size = sequencePictureSize(request);
    QJsonObject object{{"formatVersion", request.multicamGroupId.isEmpty() ? 2 : 3}, {"snapshot", QJsonDocument::fromJson(snapshot).object()},
        {"firstFrame", request.firstFrame}, {"endFrame", request.endFrame}, {"maximumBytes", request.maximumBytes},
        {"displayWidth", size.width()}, {"displayHeight", size.height()}};
    if (!request.multicamGroupId.isEmpty()) object.insert("multicamGroupId", request.multicamGroupId);
    const auto bytes = QJsonDocument(object).toJson(QJsonDocument::Compact);
    if (bytes.size() > maximumSequenceRequestBytes) return fail(error);
    *output = bytes; return true;
}
bool decodeSequencePictureRequest(const QByteArray& bytes, SequencePictureRequest* output, QString* error)
{
    if (error) error->clear();
    if (!output || bytes.isEmpty() || bytes.size() > maximumSequenceRequestBytes) return fail(error);
    QJsonParseError parse; const auto document = QJsonDocument::fromJson(bytes, &parse);
    if (parse.error != QJsonParseError::NoError || !document.isObject()) return fail(error);
    const auto object = document.object();
    const bool multicam = object["formatVersion"] == QJsonValue(3);
    if ((multicam && (object.size() != 8 || !object["multicamGroupId"].isString() || object["multicamGroupId"].toString().isEmpty()))
        || (!multicam && (object.size() != 7 || object["formatVersion"] != QJsonValue(2))) || !object["snapshot"].isObject()
        || !integer(object["displayWidth"], 1, 8192) || !integer(object["displayHeight"], 1, 8192)
        || !integer(object["firstFrame"], 0, 86400LL * 240) || !integer(object["endFrame"], 1, 86400LL * 240)
        || !integer(object["maximumBytes"], 1, maximumSequencePictureBytes)) return fail(error);
    SequencePictureRequest result;
    if (multicam) result.multicamGroupId = object["multicamGroupId"].toString();
    result.firstFrame = object["firstFrame"].toInteger(); result.endFrame = object["endFrame"].toInteger();
    result.maximumBytes = object["maximumBytes"].toInteger();
    result.displaySize = {object["displayWidth"].toInt(), object["displayHeight"].toInt()};
    if (!decodeSequenceRenderSnapshot(QJsonDocument(object["snapshot"].toObject()).toJson(QJsonDocument::Compact), &result.snapshot, error)) return false;
    if (!validSequencePictureRange(result)) return fail(error);
    *output = std::move(result); return true;
}
QJsonObject sequencePictureReceiptJson(const SequencePictureReceipt& r, const QByteArray& requestSha256)
{
    return {{"requestSha256", QString::fromLatin1(requestSha256.toHex())}, {"firstFrame", r.firstFrame}, {"frameCount", r.frameCount},
        {"width", r.width}, {"height", r.height}, {"byteCount", r.byteCount}, {"sha256", r.sha256},
        {"frameSha256", QJsonArray::fromStringList(r.frameSha256)}, {"pixelFormat", "rgba64le"}, {"colorSpace", "srgb-rec709-full"}};
}
bool readSequencePictureReceipt(const QJsonObject& o, const SequencePictureRequest& r,
    const QByteArray& requestSha256, SequencePictureReceipt* output, QString* error)
{
    if (error) error->clear();
    if (!output || !validSequencePictureRange(r)) return fail(error);
    const auto count = r.endFrame - r.firstFrame; const auto size = sequencePictureSize(r);
    if (requestSha256.size() != 32 || o.size() != 10
        || o["requestSha256"] != QJsonValue(QString::fromLatin1(requestSha256.toHex()))
        || o["firstFrame"] != QJsonValue(r.firstFrame) || o["frameCount"] != QJsonValue(count)
        || o["width"] != QJsonValue(size.width()) || o["height"] != QJsonValue(size.height())
        || o["byteCount"] != QJsonValue(count * size.width() * size.height() * 8)
        || !o["sha256"].isString() || !sha(o["sha256"].toString())
        || o["pixelFormat"] != QJsonValue("rgba64le") || o["colorSpace"] != QJsonValue("srgb-rec709-full")
        || !o["frameSha256"].isArray() || o["frameSha256"].toArray().size() != count) return fail(error);
    QStringList hashes;
    for (const auto& hash : o["frameSha256"].toArray()) {
        if (!hash.isString() || !sha(hash.toString())) return fail(error);
        hashes.append(hash.toString());
    }
    *output = {r.firstFrame, count, count * size.width() * size.height() * 8, size.width(), size.height(), o["sha256"].toString(), hashes}; return true;
}
} // 命名空间 sceneforge::media
