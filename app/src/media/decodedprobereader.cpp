#include "decodedmediaprobe.h"
#include <QJsonDocument>
#include <QRegularExpression>
#include <numeric>

namespace sceneforge::media {
bool readDecodedProbe(const QJsonObject& json, DecodedStreamProbe* output, QString* error)
{
    if (error) error->clear();
    const auto fail = [&] { if (error) *error = QStringLiteral("媒体探测回执的字段、数值或修订不一致。"); return false; };
    if (!output || QJsonDocument(json).toJson(QJsonDocument::Compact).size() > 256 * 1024) return fail();
    DecodedStreamProbe p;
    p.sha256 = json["sha256"].toString(); p.revisionId = json["revisionId"].toString();
    p.decoderId = json["decoderId"].toString(); p.mediaType = json["mediaType"].toString();
    p.fileSize = json["fileSize"].toInteger(); p.streamIndex = json["streamIndex"].toInt(-1);
    const auto timeBase = json["timeBase"].toObject(); const auto rate = json["frameRate"].toObject();
    p.timeBaseNumerator = timeBase["numerator"].toInt(); p.timeBaseDenominator = timeBase["denominator"].toInt();
    p.frameRate = {rate["numerator"].toInt(), rate["denominator"].toInt()};
    p.firstTimestamp = json["firstTimestamp"].toInteger(); p.endTimestamp = json["endTimestamp"].toInteger();
    p.frameCount = json["frameCount"].toInteger(); p.sampleCount = json["sampleCount"].toInteger();
    p.width = json["width"].toInt(); p.height = json["height"].toInt();
    p.sampleRate = json["sampleRate"].toInt(); p.channels = json["channels"].toInt();
    p.timestampsKnown = json["timestampsKnown"].toBool(); p.endKnown = json["endKnown"].toBool();
    p.continuous = json["continuous"].toBool(); p.constantFrameRate = json["constantFrameRate"].toBool();
    p.progressive = json["progressive"].toBool(); p.attributes = json["attributes"].toObject();
    static const QRegularExpression hash(QStringLiteral("\\A[0-9a-f]{64}\\z"));
    if (decodedProbeJson(p) != json || p.revisionId != decodedProbeRevision(p) || !hash.match(p.sha256).hasMatch()
        || !p.decoderId.startsWith("ffmpeg-decoded-v1:") || !hash.match(p.decoderId.mid(QStringLiteral("ffmpeg-decoded-v1:").size())).hasMatch()
        || p.fileSize <= 0 || p.fileSize > 2LL * 1024 * 1024 * 1024 || p.streamIndex < 0 || p.streamIndex > 255
        || p.timeBaseNumerator <= 0 || p.timeBaseDenominator <= 0 || p.frameCount <= 0 || p.frameCount > 86400LL * 240
        || (!p.timestampsKnown && (p.continuous || p.endKnown || p.constantFrameRate))
        || (p.endKnown ? p.endTimestamp <= p.firstTimestamp : p.endTimestamp != 0)) return fail();
    if (p.mediaType == "audio") {
        if (p.sampleRate < 8000 || p.sampleRate > 192000 || p.sampleCount <= 0 || p.sampleCount > 86400LL * p.sampleRate
            || p.channels < 1 || p.channels > 8 || p.width || p.height || p.progressive || p.constantFrameRate
            || p.frameRate != FrameRate{0, 1}) return fail();
    } else if (p.mediaType == "video") {
        if (p.width < 16 || p.height < 16 || p.width > 8192 || p.height > 8192 || p.sampleCount || p.sampleRate || p.channels
            || static_cast<qint64>(p.width) * p.height > 8192LL * 4320) return fail();
        if (p.frameRate != FrameRate{0, 1} && (p.frameRate.denominator < 1 || p.frameRate.denominator > 1001
            || p.frameRate.numerator < p.frameRate.denominator || p.frameRate.numerator > 240LL * p.frameRate.denominator
            || std::gcd(p.frameRate.numerator, p.frameRate.denominator) != 1)) return fail();
        if (p.constantFrameRate && (p.frameRate.numerator == 0 || !p.continuous || !p.endKnown)) return fail();
    } else return fail();
    *output = std::move(p); return true;
}
} // 命名空间 sceneforge::media
