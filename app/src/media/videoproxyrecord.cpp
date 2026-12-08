#include "videoproxyrecord.h"
#include <QDateTime>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QUuid>

namespace sceneforge::media {
QJsonObject videoProxyRecordJson(const VideoProxyRecord& record)
{
    return {{"formatVersion", 1}, {"policy", "sceneforge-video-proxy-v1"}, {"id", record.id}, {"assetId", record.assetId},
        {"createdAt", record.createdAt}, {"generatorDigest", record.generatorDigest},
        {"source", decodedProbeJson(record.source)}, {"proxy", decodedProbeJson(record.proxy)},
        {"plan", QJsonObject{{"maximumDimension", record.plan.maximumDimension}, {"width", record.plan.width}, {"height", record.plan.height},
            {"aspectNumerator", record.plan.aspectNumerator}, {"aspectDenominator", record.plan.aspectDenominator}}}};
}
bool readVideoProxyRecord(const QJsonObject& json, VideoProxyRecord* output, QString* error)
{
    if (error) error->clear();
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    if (!output || QJsonDocument(json).toJson(QJsonDocument::Compact).size() > 65536)
        return fail(QStringLiteral("代理登记缺少输出或超出大小限额。"));
    VideoProxyRecord record;
    record.id = json["id"].toString(); record.assetId = json["assetId"].toString();
    record.createdAt = json["createdAt"].toString(); record.generatorDigest = json["generatorDigest"].toString();
    const auto uuid = [](const QString& id) { const QUuid parsed(id); return !parsed.isNull() && parsed.toString(QUuid::WithoutBraces) == id; };
    static const QRegularExpression hash(QStringLiteral("\\A[0-9a-f]{64}\\z"));
    const auto time = QDateTime::fromString(record.createdAt, Qt::ISODateWithMs);
    if (!uuid(record.id) || !uuid(record.assetId) || !hash.match(record.generatorDigest).hasMatch()
        || !time.isValid() || time.toUTC().toString(Qt::ISODateWithMs) != record.createdAt)
        return fail(QStringLiteral("代理登记的身份、生成组件或时间无效。"));
    if (!readDecodedProbe(json["source"].toObject(), &record.source, error)
        || !readDecodedProbe(json["proxy"].toObject(), &record.proxy, error)) return false;
    const auto plan = json["plan"].toObject();
    record.plan = {plan["maximumDimension"].toInt(), plan["width"].toInt(), plan["height"].toInt(),
        plan["aspectNumerator"].toInt(), plan["aspectDenominator"].toInt()};
    if (!validateVideoProxyCorrespondence(record.source, record.proxy, record.plan, error)) return false;
    if (videoProxyRecordJson(record) != json) return fail(QStringLiteral("代理登记含未知、缺失或取整字段，未采用结果。"));
    *output = std::move(record); return true;
}
} // 命名空间 sceneforge::media
