#include "decodedmediaprobe.h"
#include <QJsonDocument>
#include <QUuid>

namespace sceneforge::media {
QJsonObject decodedProbeJson(const DecodedStreamProbe& p)
{
    return {{"formatVersion", 1}, {"policy", "decoded-stream-v1"}, {"sha256", p.sha256}, {"revisionId", p.revisionId},
        {"decoderId", p.decoderId}, {"mediaType", p.mediaType}, {"fileSize", p.fileSize}, {"streamIndex", p.streamIndex},
        {"timeBase", QJsonObject{{"numerator", p.timeBaseNumerator}, {"denominator", p.timeBaseDenominator}}},
        {"firstTimestamp", p.firstTimestamp}, {"endTimestamp", p.endTimestamp}, {"frameCount", p.frameCount}, {"sampleCount", p.sampleCount},
        {"width", p.width}, {"height", p.height}, {"sampleRate", p.sampleRate}, {"channels", p.channels},
        {"frameRate", QJsonObject{{"numerator", p.frameRate.numerator}, {"denominator", p.frameRate.denominator}}},
        {"timestampsKnown", p.timestampsKnown}, {"endKnown", p.endKnown}, {"continuous", p.continuous},
        {"constantFrameRate", p.constantFrameRate}, {"progressive", p.progressive}, {"attributes", p.attributes}};
}
QString decodedProbeRevision(const DecodedStreamProbe& probe)
{
    auto json = decodedProbeJson(probe); json.remove("revisionId");
    // 固定命名空间 + 实际原件/流/解码事实/运行库身份；相同探测可重建，不按时间生成新身份。
    return QUuid::createUuidV5(QUuid("8c371142-4976-5ab0-b03a-5c7b7ea4b3c5"),
        QJsonDocument(json).toJson(QJsonDocument::Compact)).toString(QUuid::WithoutBraces);
}
} // 命名空间 sceneforge::media
