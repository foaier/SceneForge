#include "sequencerendersnapshot.h"
#include "sequencesubtitleoverlaycodec.h"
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
    bool withProxies = false;
    for (const auto& source : snapshot.sources) {
        QJsonObject object{{"assetId", source.assetId}, {"originalPath", source.originalPath}, {"probe", decodedProbeJson(source.probe)},
            {"audioPath", source.audioPath}, {"audioSha256", source.audioSha256}};
        if (source.proxy) {
            object["proxy"] = QJsonObject{{"path", source.proxy->path}, {"record", videoProxyRecordJson(source.proxy->record)}};
            withProxies = true;
        }
        sources.append(object);
    }
    auto duckedIds = snapshot.duckedClipIds.values(); std::sort(duckedIds.begin(), duckedIds.end());
    const bool withSubtitles = !snapshot.subtitles.isEmpty();
    QJsonObject json{{"formatVersion", withSubtitles ? 5 : withProxies ? 4 : snapshot.images.isEmpty() ? 2 : 3}, {"sequence", QJsonDocument::fromJson(sequence).object()},
        {"contextDigest", QString::fromLatin1(snapshot.contextDigest.toHex())}, {"sources", sources},
        {"duckedClipIds", QJsonArray::fromStringList(duckedIds)}};
    if (!snapshot.images.isEmpty() || withProxies || withSubtitles) {
        QJsonArray images;
        for (const auto& source : snapshot.images) images.append(QJsonObject{{"assetId", source.assetId}, {"path", source.path},
            {"sha256", source.sha256}, {"fileSize", QString::number(source.fileSize)}});
        json["images"] = images;
    }
    if (withSubtitles) json["subtitles"] = sequenceSubtitleOverlaysJson(snapshot.subtitles);
    const auto bytes = QJsonDocument(json).toJson(QJsonDocument::Compact);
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
        const bool withSubtitles = json["formatVersion"] == QJsonValue(5);
        const bool withProxies = json["formatVersion"] == QJsonValue(4) || withSubtitles;
        const bool withImages = json["formatVersion"] == QJsonValue(3) || withProxies;
        if (withSubtitles) keys(json, {"formatVersion", "sequence", "contextDigest", "sources", "duckedClipIds", "images", "subtitles"});
        else if (withImages) keys(json, {"formatVersion", "sequence", "contextDigest", "sources", "duckedClipIds", "images"});
        else keys(json, {"formatVersion", "sequence", "contextDigest", "sources", "duckedClipIds"});
        check((withImages || json["formatVersion"] == QJsonValue(2)) && json["sequence"].isObject() && json["sources"].isArray() && json["duckedClipIds"].isArray());
        SequenceRenderSnapshot result;
        if (withSubtitles) { result.subtitles = readSequenceSubtitleOverlays(json["subtitles"]); check(!result.subtitles.isEmpty()); }
        if (withImages) {
            check(json["images"].isArray()); const auto images = json["images"].toArray(); check((withProxies || !images.isEmpty()) && images.size() <= 512);
            for (const auto& value : images) {
                check(value.isObject()); const auto item = value.toObject(); keys(item, {"assetId", "path", "sha256", "fileSize"});
                const auto sizeText = text(item, "fileSize"); bool ok = false; const auto size = sizeText.toLongLong(&ok);
                check(ok && QString::number(size) == sizeText);
                result.images.append({text(item, "assetId"), text(item, "path"), text(item, "sha256"), size});
            }
        }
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
            const bool proxy = withProxies && object.contains("proxy");
            if (proxy) keys(object, {"assetId", "originalPath", "probe", "audioPath", "audioSha256", "proxy"});
            else keys(object, {"assetId", "originalPath", "probe", "audioPath", "audioSha256"});
            check(object["probe"].isObject());
            SequenceRenderSource source; source.assetId = text(object, "assetId"); source.originalPath = text(object, "originalPath");
            source.audioPath = text(object, "audioPath"); source.audioSha256 = text(object, "audioSha256");
            if (!readDecodedProbe(object["probe"].toObject(), &source.probe, error)) return false;
            if (proxy) {
                check(object["proxy"].isObject()); const auto value = object["proxy"].toObject(); keys(value, {"path", "record"});
                SequenceRenderProxy binding; binding.path = text(value, "path"); check(value["record"].isObject());
                if (!readVideoProxyRecord(value["record"].toObject(), &binding.record, error)) return false;
                source.proxy = std::move(binding);
            }
            if (source.probe.mediaType == "audio") {
                const auto& p = source.probe;
                source.audioFormat = {p.channels, p.sampleRate, 32, p.channels * 4, p.sampleCount, 44, p.sampleCount * p.channels * 4};
                source.audioFormat.floatingPoint = true;
            }
            result.sources.append(std::move(source));
        }
        if (!withSubtitles) check(withProxies == std::any_of(result.sources.cbegin(), result.sources.cend(), [](const auto& source) { return source.proxy.has_value(); }));
        if (!validateSequenceRenderSnapshot(result, error)) return false;
        *output = std::move(result); return true;
    } catch (const std::exception&) { if (error) *error = QStringLiteral("剪辑任务快照字段、格式或资源上限无效。"); return false; }
}
}
