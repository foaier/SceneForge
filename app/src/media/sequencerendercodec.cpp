#include "sequencerendersnapshot.h"
#include "../project/editsequencecodec.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <stdexcept>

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
    const auto bytes = QJsonDocument(QJsonObject{{"formatVersion", 1}, {"sequence", QJsonDocument::fromJson(sequence).object()},
        {"contextDigest", QString::fromLatin1(snapshot.contextDigest.toHex())}, {"sources", sources}}).toJson(QJsonDocument::Compact);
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
        keys(json, {"formatVersion", "sequence", "contextDigest", "sources"});
        check(json["formatVersion"] == QJsonValue(1) && json["sequence"].isObject() && json["sources"].isArray());
        SequenceRenderSnapshot result;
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
