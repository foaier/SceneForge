#include "sequenceexportrequest.h"

#include <QJsonDocument>
#include <limits>

namespace sceneforge::media {
namespace {
bool fail(QString* error)
{
    if (error) *error = QStringLiteral("成片任务请求字段、剪辑快照或输出规格无效。 ");
    return false;
}

bool integer(const QJsonValue& value, int minimum, int maximum)
{
    const auto number = value.toDouble(std::numeric_limits<double>::quiet_NaN());
    return value.isDouble() && number >= minimum && number <= maximum
        && number == double(value.toInteger(minimum - 1));
}

bool readOptions(const QJsonObject& object, SequenceExportOptions* output)
{
    if (!output || object.size() != 5 + (object.contains("profile") ? 1 : 0)
            + (object.contains("fileMetadata") ? 1 : 0) + (object.contains("visibleLabel") ? 1 : 0) + (object.contains("labelPosition") ? 1 : 0)
        || (object.contains("profile") && !object["profile"].isString()) || !integer(object["maximumDimension"], 720, 3840)
        || !integer(object["rateNumerator"], 1, 60000) || !integer(object["rateDenominator"], 1, 1001)
        || !integer(object["audioChannels"], 1, 2) || !integer(object["videoBitrate"], 500000, 50000000)) return false;
    SequenceExportOptions result;
    result.maximumDimension = object["maximumDimension"].toInt();
    result.frameRate = {object["rateNumerator"].toInt(), object["rateDenominator"].toInt()};
    result.audioChannels = object["audioChannels"].toInt();
    result.videoBitrate = object["videoBitrate"].toInt();
    result.profile = object.value("profile").toString(QStringLiteral("mp4_h264"));
    for (const auto& key : {"fileMetadata", "visibleLabel", "labelPosition"})
        if (object.contains(key) && !object[key].isString()) return false;
    result.fileMetadata = object.value("fileMetadata").toString();
    result.visibleLabel = object.value("visibleLabel").toString();
    result.labelPosition = object.value("labelPosition").toString("top");
    *output = result;
    return true;
}

QJsonObject optionsJson(const SequenceExportOptions& options)
{
    return {{"maximumDimension", options.maximumDimension},
        {"rateNumerator", options.frameRate.numerator}, {"rateDenominator", options.frameRate.denominator},
        {"audioChannels", options.audioChannels}, {"videoBitrate", options.videoBitrate}, {"profile", options.profile},
        {"fileMetadata", options.fileMetadata}, {"visibleLabel", options.visibleLabel}, {"labelPosition", options.labelPosition}};
}
}

bool encodeSequenceExportRequest(const SequenceExportRequest& request, QByteArray* output, QString* error)
{
    if (error) error->clear();
    if (!output) return fail(error);
    SequenceExportPlan plan;
    if (!makeSequenceExportPlan(request.snapshot.sequence, request.options, &plan, error)) return false;
    QByteArray snapshot;
    if (!encodeSequenceRenderSnapshot(request.snapshot, &snapshot, error)) return false;
    const auto bytes = QJsonDocument(QJsonObject{{"formatVersion", 1}, {"snapshot", QJsonDocument::fromJson(snapshot).object()},
        {"options", optionsJson(request.options)}}).toJson(QJsonDocument::Compact);
    if (bytes.size() > maximumSequenceExportRequestBytes) return fail(error);
    *output = bytes;
    return true;
}

bool decodeSequenceExportRequest(const QByteArray& bytes, SequenceExportRequest* output, QString* error)
{
    if (error) error->clear();
    if (!output || bytes.isEmpty() || bytes.size() > maximumSequenceExportRequestBytes) return fail(error);
    QJsonParseError parse;
    const auto document = QJsonDocument::fromJson(bytes, &parse);
    if (parse.error != QJsonParseError::NoError || !document.isObject()) return fail(error);
    const auto object = document.object();
    if (object.size() != 3 || object["formatVersion"] != QJsonValue(1)
        || !object["snapshot"].isObject() || !object["options"].isObject()) return fail(error);

    SequenceExportRequest result;
    if (!readOptions(object["options"].toObject(), &result.options)) return fail(error);
    if (!decodeSequenceRenderSnapshot(QJsonDocument(object["snapshot"].toObject()).toJson(QJsonDocument::Compact),
        &result.snapshot, error)) return false;
    SequenceExportPlan checked;
    if (!makeSequenceExportPlan(result.snapshot.sequence, result.options, &checked, error)) return false;
    *output = std::move(result);
    return true;
}

} // namespace sceneforge::media
