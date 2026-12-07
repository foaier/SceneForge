#include "sequencerendersnapshot.h"
#include "../project/editsequencecodec.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <stdexcept>
#include <algorithm>

namespace sceneforge::media {
namespace {
constexpr qsizetype maximumBytes = 20 * 1024 * 1024;
void check(bool ok) { if (!ok) throw std::runtime_error("invalid render snapshot"); }
void keys(const QJsonObject& value, std::initializer_list<const char*> names)
{ check(value.size() == qsizetype(names.size())); for (const auto name : names) check(value.contains(QLatin1String(name))); }
QString text(const QJsonObject& value, const char* name)
{ check(value[QLatin1String(name)].isString()); return value[QLatin1String(name)].toString(); }
}
bool encodeSequenceRenderSnapshot(const SequenceRenderSnapshot& snapshot, QByteArray* output, QString* error)
{
    if (error) error->clear();
    if (!output || !validateSequenceRenderSnapshot(snapshot, error)) return false;
    QByteArray sequence;
    if (!project::encodeEditSequence(snapshot.sequence, &sequence, error)) return false;
    QJsonArray sources;
    for (const auto& source : snapshot.sources) sources.append(QJsonObject{
        {"assetId", source.assetId}, {"originalPath", source.originalPath}, {"probe", decodedProbeJson(source.probe)},
        {"audioPath", source.audioPath}, {"audioSha256", source.audioSha256}});
    auto duckedIds = snapshot.duckedClipIds.values(); std::sort(duckedIds.begin(), duckedIds.end());
    const auto bytes = QJsonDocument(QJsonObject{{"formatVersion", 2}, {"sequence", QJsonDocument::fromJson(sequence).object()},
        {"contextDigest", QString::fromLatin1(snapshot.contextDigest.toHex())}, {"sources", sources},
        {"duckedClipIds", QJsonArray::fromStringList(duckedIds)}}).toJson(QJsonDocument::Compact);
    if (bytes.size() > maximumBytes) { if (error) *error = QStringLiteral("剪辑任务快照超过传递上限。"); return false; }
    *output = bytes; return true;
}
bool decodeSequenceRenderSnapshot(const QByteArray& bytes, SequenceRenderSnapshot* output, QString* error)
{
    if (error) error->clear();
    try {
        check(output && !bytes.isEmpty() && bytes.size() <= maximumBytes);
        QJsonParseError parse; const auto document = QJsonDocument::fromJson(bytes, &parse);
        check(parse.error == QJsonParseError::NoError && document.isObject()); const auto json = document.object();
        keys(json, {"formatVersion", "sequence", "contextDigest", "sources", "duckedClipIds"});
        check(json["formatVersion"] == QJsonValue(2) && json["sequence"].isObject() && json["sources"].isArray() && json["duckedClipIds"].isArray());
        SequenceRenderSnapshot result;
        const auto duckedIds = json["duckedClipIds"].toArray(); check(duckedIds.size() <= 10000);
        for (const auto& value : duckedIds) {
            check(value.isString() && !value.toString().isEmpty() && !result.duckedClipIds.contains(value.toString()));
            result.duckedClipIds.insert(value.toString());
        }
        if (!project::decodeEditSequence(QJsonDocument(json["sequence"].toObject()).toJson(QJsonDocument::Compact), &result.sequence, error)) return false;
        const auto digest = text(json, "contextDigest"); result.contextDigest = QByteArray::fromHex(digest.toLatin1());
        check(QString::fromLatin1(result.contextDigest.toHex()) == digest && result.contextDigest.size() == 32);
        const auto sources = json["sources"].toArray(); check(sources.size() <= 512);
        for (const auto& item : sources) {
            check(item.isObject()); const auto object = item.toObject();
            keys(object, {"assetId", "originalPath", "probe", "audioPath", "audioSha256"}); check(object["probe"].isObject());
            SequenceRenderSource source; source.assetId = text(object, "assetId"); source.originalPath = text(object, "originalPath");
            source.audioPath = text(object, "audioPath"); source.audioSha256 = text(object, "audioSha256");
            if (!readDecodedProbe(object["probe"].toObject(), &source.probe, error)) return false;
            if (source.probe.mediaType == "audio") {
                const auto& p = source.probe;
                source.audioFormat = {p.channels, p.sampleRate, 32, p.channels * 4, p.sampleCount, 44, p.sampleCount * p.channels * 4};
                source.audioFormat.floatingPoint = true;
            }
            result.sources.append(std::move(source));
        }
        if (!validateSequenceRenderSnapshot(result, error)) return false;
        *output = std::move(result); return true;
    } catch (const std::exception&) { if (error) *error = QStringLiteral("剪辑任务快照字段、格式或资源上限无效。"); return false; }
}
}
