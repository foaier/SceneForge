#include "editsequencecodec.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace sceneforge::project {
namespace {
constexpr qsizetype maximumBytes = 16 * 1024 * 1024;
void check(bool condition)
{ if (!condition) throw std::runtime_error("invalid sequence JSON"); }
void keys(const QJsonObject& object, std::initializer_list<const char*> expected)
{
    check(object.size() == static_cast<qsizetype>(expected.size()));
    for (const auto key : expected) check(object.contains(QLatin1String(key)));
}
QString string(const QJsonObject& object, const char* key)
{ const auto value = object.value(QLatin1String(key)); check(value.isString()); return value.toString(); }
bool boolean(const QJsonObject& object, const char* key)
{ const auto value = object.value(QLatin1String(key)); check(value.isBool()); return value.toBool(); }
qint64 integer(const QJsonObject& object, const char* key, qint64 maximum = 86400LL * 192000)
{
    const auto value = object.value(QLatin1String(key));
    const auto number = value.toDouble(-1);
    check(value.isDouble() && std::isfinite(number) && number >= 0 && number <= maximum && std::floor(number) == number);
    return static_cast<qint64>(number);
}
QJsonObject object(const QJsonValue& value)
{ check(value.isObject()); return value.toObject(); }
QJsonArray array(const QJsonObject& object, const char* key, qsizetype maximum)
{
    const auto value = object.value(QLatin1String(key));
    check(value.isArray() && value.toArray().size() <= maximum);
    return value.toArray();
}
QJsonObject rateMap(media::FrameRate rate)
{ return {{"numerator", rate.numerator}, {"denominator", rate.denominator}}; }
media::FrameRate readRate(const QJsonValue& value)
{
    const auto v = object(value); keys(v, {"numerator", "denominator"});
    return {static_cast<int>(integer(v, "numerator", std::numeric_limits<int>::max())),
            static_cast<int>(integer(v, "denominator", std::numeric_limits<int>::max()))};
}
QJsonObject sourceMap(const SequenceSource& source)
{ return {{"assetId", source.assetId}, {"sha256", source.sha256}, {"probeRevisionId", source.probeRevisionId}, {"streamIndex", source.streamIndex}}; }
SequenceSource readSource(const QJsonValue& value)
{
    const auto v = object(value); keys(v, {"assetId", "sha256", "probeRevisionId", "streamIndex"});
    return {string(v, "assetId"), string(v, "sha256"), string(v, "probeRevisionId"), static_cast<int>(integer(v, "streamIndex", 255))};
}
QJsonObject videoMap(const SequenceVideoClip& clip)
{
    return {{"id", clip.id}, {"shotId", clip.shotId}, {"source", sourceMap(clip.source)}, {"sourceRate", rateMap(clip.sourceRate)},
        {"sourceFrameCount", clip.sourceFrameCount}, {"sourceIn", clip.sourceIn}, {"sourceOut", clip.sourceOut}, {"startFrame", clip.startFrame}};
}
SequenceVideoClip readVideo(const QJsonValue& value)
{
    const auto v = object(value);
    keys(v, {"id", "shotId", "source", "sourceRate", "sourceFrameCount", "sourceIn", "sourceOut", "startFrame"});
    SequenceVideoClip clip;
    clip.id = string(v, "id"); clip.shotId = string(v, "shotId"); clip.source = readSource(v["source"]);
    clip.sourceRate = readRate(v["sourceRate"]); clip.sourceFrameCount = integer(v, "sourceFrameCount");
    clip.sourceIn = integer(v, "sourceIn"); clip.sourceOut = integer(v, "sourceOut"); clip.startFrame = integer(v, "startFrame");
    return clip;
}
QJsonObject audioMap(const SequenceAudioClip& clip)
{
    return {{"id", clip.id}, {"dialogueId", clip.dialogueId}, {"soundCueId", clip.soundCueId}, {"candidateId", clip.candidateId},
        {"source", sourceMap(clip.source)}, {"sourceSampleRate", clip.sourceSampleRate}, {"sourceSampleCount", clip.sourceSampleCount},
        {"sourceIn", clip.sourceIn}, {"sourceOut", clip.sourceOut}, {"startSample", clip.startSample}, {"gainDb", clip.gainDb}, {"muted", clip.muted}};
}
SequenceAudioClip readAudio(const QJsonValue& value)
{
    const auto v = object(value);
    keys(v, {"id", "dialogueId", "soundCueId", "candidateId", "source", "sourceSampleRate", "sourceSampleCount",
             "sourceIn", "sourceOut", "startSample", "gainDb", "muted"});
    SequenceAudioClip clip;
    clip.id = string(v, "id"); clip.dialogueId = string(v, "dialogueId"); clip.soundCueId = string(v, "soundCueId");
    clip.candidateId = string(v, "candidateId"); clip.source = readSource(v["source"]);
    clip.sourceSampleRate = static_cast<int>(integer(v, "sourceSampleRate", 192000));
    clip.sourceSampleCount = integer(v, "sourceSampleCount"); clip.sourceIn = integer(v, "sourceIn");
    clip.sourceOut = integer(v, "sourceOut"); clip.startSample = integer(v, "startSample");
    check(v["gainDb"].isDouble()); clip.gainDb = v["gainDb"].toDouble(); clip.muted = boolean(v, "muted");
    return clip;
}
}

bool encodeEditSequence(const EditSequenceDraft& sequence, QByteArray* output, QString* error)
{
    if (error) error->clear();
    if (!output) { if (error) *error = QStringLiteral("缺少剪辑版本编码的接收对象。"); return false; }
    if (!validateEditSequence(sequence, error)) return false;
    QJsonArray videoTracks, audioTracks, subtitles;
    for (const auto& track : sequence.videoTracks) {
        QJsonArray clips; for (const auto& clip : track.clips) clips.append(videoMap(clip));
        videoTracks.append(QJsonObject{{"id", track.id}, {"name", track.name}, {"visible", track.visible}, {"clips", clips}});
    }
    for (const auto& track : sequence.audioTracks) {
        QJsonArray clips; for (const auto& clip : track.clips) clips.append(audioMap(clip));
        audioTracks.append(QJsonObject{{"id", track.id}, {"name", track.name}, {"muted", track.muted}, {"clips", clips}});
    }
    for (const auto& link : sequence.subtitleBindings) subtitles.append(QJsonObject{
        {"id", link.id}, {"trackId", link.trackId}, {"trackRevisionId", link.trackRevisionId}, {"timelineDigest", link.timelineDigest},
        {"sourceInMilliseconds", link.sourceInMilliseconds}, {"sourceOutMilliseconds", link.sourceOutMilliseconds}, {"startSample", link.startSample}});
    const QJsonObject document{{"formatVersion", 2}, {"sequenceId", sequence.sequenceId}, {"versionId", sequence.versionId},
        {"revisionId", sequence.revisionId}, {"episodeId", sequence.episodeId}, {"parentVersionId", sequence.parentVersionId},
        {"name", sequence.name}, {"language", sequence.language}, {"frameRate", rateMap(sequence.frameRate)},
        {"width", sequence.width}, {"height", sequence.height}, {"sampleRate", sequence.sampleRate},
        {"videoTracks", videoTracks}, {"audioTracks", audioTracks}, {"subtitleBindings", subtitles}};
    auto result = QJsonDocument(document).toJson(QJsonDocument::Compact);
    if (result.size() > maximumBytes) { if (error) *error = QStringLiteral("剪辑版本数据超过 16 MiB。"); return false; }
    *output = std::move(result); return true;
}

bool decodeEditSequence(const QByteArray& input, EditSequenceDraft* output, QString* error)
{
    if (error) error->clear();
    try {
        check(output && !input.isEmpty() && input.size() <= maximumBytes && QString::fromUtf8(input).toUtf8() == input);
        const auto parsed = QJsonDocument::fromJson(input);
        check(parsed.isObject());
        const auto v = parsed.object();
        const auto version = integer(v, "formatVersion", 2); check(version == 1 || version == 2);
        if (version == 1) keys(v, {"formatVersion", "sequenceId", "versionId", "revisionId", "episodeId", "parentVersionId",
                 "name", "language", "frameRate", "width", "height", "sampleRate", "videoTracks", "audioTracks"});
        else keys(v, {"formatVersion", "sequenceId", "versionId", "revisionId", "episodeId", "parentVersionId",
                 "name", "language", "frameRate", "width", "height", "sampleRate", "videoTracks", "audioTracks", "subtitleBindings"});
        EditSequenceDraft sequence;
        sequence.sequenceId = string(v, "sequenceId"); sequence.versionId = string(v, "versionId");
        sequence.revisionId = string(v, "revisionId"); sequence.episodeId = string(v, "episodeId");
        sequence.parentVersionId = string(v, "parentVersionId"); sequence.name = string(v, "name"); sequence.language = string(v, "language");
        sequence.frameRate = readRate(v["frameRate"]); sequence.width = static_cast<int>(integer(v, "width", 8192));
        sequence.height = static_cast<int>(integer(v, "height", 8192)); sequence.sampleRate = static_cast<int>(integer(v, "sampleRate", 192000));
        if (version == 2) for (const auto& item : array(v, "subtitleBindings", 128)) {
            const auto link = object(item);
            keys(link, {"id", "trackId", "trackRevisionId", "timelineDigest", "sourceInMilliseconds", "sourceOutMilliseconds", "startSample"});
            sequence.subtitleBindings.append({string(link, "id"), string(link, "trackId"), string(link, "trackRevisionId"), string(link, "timelineDigest"),
                integer(link, "sourceInMilliseconds", 86400000), integer(link, "sourceOutMilliseconds", 86400000), integer(link, "startSample")});
        }
        qsizetype count = 0;
        for (const auto& entry : array(v, "videoTracks", 128)) {
            const auto t = object(entry); keys(t, {"id", "name", "visible", "clips"});
            SequenceVideoTrack track{string(t, "id"), string(t, "name"), boolean(t, "visible"), {}};
            for (const auto& clip : array(t, "clips", 10000)) { check(++count <= 10000); track.clips.append(readVideo(clip)); }
            sequence.videoTracks.append(track);
        }
        for (const auto& entry : array(v, "audioTracks", 128)) {
            const auto t = object(entry); keys(t, {"id", "name", "muted", "clips"});
            SequenceAudioTrack track{string(t, "id"), string(t, "name"), boolean(t, "muted"), {}};
            for (const auto& clip : array(t, "clips", 10000)) { check(++count <= 10000); track.clips.append(readAudio(clip)); }
            sequence.audioTracks.append(track);
        }
        if (!validateEditSequence(sequence, error)) return false;
        *output = std::move(sequence); return true;
    } catch (const std::exception&) {
        if (error) *error = QStringLiteral("剪辑版本格式、字段类型或数据范围损坏，原记录已保留。");
        return false;
    }
}

} // 命名空间 sceneforge::project
