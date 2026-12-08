#include "mediastreaminventory.h"
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QStringList>

namespace sceneforge::media {
QJsonObject mediaStreamInventoryJson(const MediaStreamInventory& inventory)
{
    QJsonArray streams;
    for (const auto& stream : inventory.streams) streams.append(QJsonObject{
        {"index", stream.index}, {"type", stream.type}, {"codec", stream.codec}, {"language", stream.language},
        {"decoderAvailable", stream.decoderAvailable}, {"attachedPicture", stream.attachedPicture},
        {"width", stream.width}, {"height", stream.height}, {"sampleRate", stream.sampleRate}, {"channels", stream.channels},
        {"durationTicks", stream.durationTicks}, {"timeBaseNumerator", stream.timeBaseNumerator},
        {"timeBaseDenominator", stream.timeBaseDenominator}});
    return {{"formatVersion", 1}, {"sha256", inventory.sha256}, {"revisionId", inventory.revisionId},
        {"decoderId", inventory.decoderId}, {"container", inventory.container}, {"fileSize", inventory.fileSize}, {"streams", streams}};
}
QString mediaStreamInventoryRevision(const MediaStreamInventory& inventory)
{
    auto json = mediaStreamInventoryJson(inventory); json.remove("revisionId");
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(json).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
}
bool readMediaStreamInventory(const QJsonObject& json, MediaStreamInventory* output, QString* error)
{
    if (error) error->clear();
    const auto fail = [&] { if (error) *error = QStringLiteral("媒体流清单的字段、身份或数值无效，未采用结果。"); return false; };
    if (!output || QJsonDocument(json).toJson(QJsonDocument::Compact).size() > 262144) return fail();
    MediaStreamInventory value;
    value.sha256 = json["sha256"].toString(); value.revisionId = json["revisionId"].toString();
    value.decoderId = json["decoderId"].toString(); value.container = json["container"].toString(); value.fileSize = json["fileSize"].toInteger();
    const auto streams = json["streams"].toArray();
    static const QRegularExpression hash(QStringLiteral("\\A[0-9a-f]{64}\\z"));
    if (!hash.match(value.sha256).hasMatch() || !value.decoderId.startsWith("ffmpeg-decoded-v1:")
        || !hash.match(value.decoderId.mid(QStringLiteral("ffmpeg-decoded-v1:").size())).hasMatch()
        || value.fileSize <= 0 || value.fileSize > 2LL * 1024 * 1024 * 1024 || value.container.isEmpty() || value.container.size() > 256
        || streams.empty() || streams.size() > 256) return fail();
    for (const auto& item : streams) {
        const auto object = item.toObject(); MediaStreamHeader stream;
        stream.index = object["index"].toInt(-1); stream.type = object["type"].toString(); stream.codec = object["codec"].toString();
        stream.language = object["language"].toString(); stream.decoderAvailable = object["decoderAvailable"].toBool();
        stream.attachedPicture = object["attachedPicture"].toBool(); stream.width = object["width"].toInt(); stream.height = object["height"].toInt();
        stream.sampleRate = object["sampleRate"].toInt(); stream.channels = object["channels"].toInt();
        stream.durationTicks = object["durationTicks"].toInteger(-1);
        stream.timeBaseNumerator = object["timeBaseNumerator"].toInt(); stream.timeBaseDenominator = object["timeBaseDenominator"].toInt();
        if (stream.index != value.streams.size() || !QStringList{"video", "audio", "subtitle", "attachment", "data", "unknown"}.contains(stream.type)
            || stream.codec.isEmpty() || stream.codec.size() > 128 || stream.language.size() > 64
            || stream.width < 0 || stream.height < 0 || stream.sampleRate < 0 || stream.channels < 0
            || stream.durationTicks < -1 || stream.timeBaseNumerator < 0 || stream.timeBaseDenominator < 1
            || stream.durationTicks > (qint64(1) << 52)) return fail();
        value.streams.append(stream);
    }
    // 严格重编码拒绝未知字段、取整、字符串数字以及缺失的布尔值。
    if (mediaStreamInventoryJson(value) != json || value.revisionId != mediaStreamInventoryRevision(value)) return fail();
    *output = std::move(value); return true;
}
} // 命名空间 sceneforge::media
