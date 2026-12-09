#include "editsequencecodec.h"
#include "sequencesubtitlestylecodec.h"
#include "sequenceaudioautomationcodec.h"
#include "sequenceaudioeffectcodec.h"
#include "sequenceproductioncodec.h"
#include "sequencegraphiccodec.h"
#include "sequencewindowcodec.h"
#include "sequencesynccodec.h"
#include "sequencemulticamcodec.h"
#include "sequencevideoeffectcodec.h"
#include "sequencevideoretimecodec.h"
#include "sequencevideotransitioncodec.h"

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
QJsonValue timingMap(const std::optional<SequenceVideoTiming>& timing)
{
    if (!timing) return QJsonValue(QJsonValue::Null);
    return QJsonObject{{"startNumerator", QString::number(timing->start.numerator)},
        {"startDenominator", QString::number(timing->start.denominator)},
        {"durationRate", rateMap(timing->durationRate)}, {"durationFrames", timing->durationFrames}};
}
std::optional<SequenceVideoTiming> readTiming(const QJsonValue& value)
{
    if (value.isNull()) return std::nullopt;
    const auto v = object(value); keys(v, {"startNumerator", "startDenominator", "durationRate", "durationFrames"});
    const auto exactInteger = [&](const char* key) {
        const auto text = string(v, key); bool ok = false; const auto number = text.toLongLong(&ok);
        check(ok && QString::number(number) == text); return number;
    };
    return SequenceVideoTiming{{exactInteger("startNumerator"), exactInteger("startDenominator")},
        readRate(v["durationRate"]), integer(v, "durationFrames", 86400LL * 240)};
}
QJsonObject videoMap(const SequenceVideoClip& clip, int version)
{
    QJsonObject result{{"id", clip.id}, {"shotId", clip.shotId}, {"source", sourceMap(clip.source)}, {"sourceRate", rateMap(clip.sourceRate)},
        {"sourceFrameCount", clip.sourceFrameCount}, {"sourceIn", clip.sourceIn}, {"sourceOut", clip.sourceOut}, {"startFrame", clip.startFrame}};
    if (version >= 3) result.insert("timelineFrames", clip.timelineFrames);
    if (version >= 4) result.insert("timing", timingMap(clip.timing));
    if (version >= 12) result.insert("window", videoWindowJson(clip.window, version));
    if (version >= 16) result.insert("multicam", sequenceMulticamOriginJson(clip.multicam));
    if (version >= 17) result.insert("effects", sequenceVideoEffectsJson(clip.effects));
    if (version >= 18) result.insert("retime", sequenceVideoRetimeJson(clip.retime));
    return result;
}
SequenceVideoClip readVideo(const QJsonValue& value, int version)
{
    const auto v = object(value);
    if (version >= 18) keys(v, {"id", "shotId", "source", "sourceRate", "sourceFrameCount", "sourceIn", "sourceOut", "startFrame", "timelineFrames", "timing", "window", "multicam", "effects", "retime"});
    else if (version >= 17) keys(v, {"id", "shotId", "source", "sourceRate", "sourceFrameCount", "sourceIn", "sourceOut", "startFrame", "timelineFrames", "timing", "window", "multicam", "effects"});
    else if (version >= 16) keys(v, {"id", "shotId", "source", "sourceRate", "sourceFrameCount", "sourceIn", "sourceOut", "startFrame", "timelineFrames", "timing", "window", "multicam"});
    else if (version >= 12) keys(v, {"id", "shotId", "source", "sourceRate", "sourceFrameCount", "sourceIn", "sourceOut", "startFrame", "timelineFrames", "timing", "window"});
    else if (version >= 4) keys(v, {"id", "shotId", "source", "sourceRate", "sourceFrameCount", "sourceIn", "sourceOut", "startFrame", "timelineFrames", "timing"});
    else if (version >= 3) keys(v, {"id", "shotId", "source", "sourceRate", "sourceFrameCount", "sourceIn", "sourceOut", "startFrame", "timelineFrames"});
    else keys(v, {"id", "shotId", "source", "sourceRate", "sourceFrameCount", "sourceIn", "sourceOut", "startFrame"});
    SequenceVideoClip clip;
    clip.id = string(v, "id"); clip.shotId = string(v, "shotId"); clip.source = readSource(v["source"]);
    clip.sourceRate = readRate(v["sourceRate"]); clip.sourceFrameCount = integer(v, "sourceFrameCount");
    clip.sourceIn = integer(v, "sourceIn"); clip.sourceOut = integer(v, "sourceOut"); clip.startFrame = integer(v, "startFrame");
    if (version >= 3) clip.timelineFrames = integer(v, "timelineFrames", 86400LL * 240);
    if (version >= 4) clip.timing = readTiming(v["timing"]);
    if (version >= 12) clip.window = readVideoWindowJson(v["window"], version);
    if (version >= 16) clip.multicam = readSequenceMulticamOrigin(v["multicam"]);
    if (version >= 17) clip.effects = readSequenceVideoEffects(v["effects"]);
    // 新效果不能伪装成旧格式，防止旧版本读取后丢失处理语义。
    if (version < 20) for (const auto& effect : clip.effects) check(effect.kind != "colorGrade");
    if (version < 21) for (const auto& effect : clip.effects) check(effect.kind != "mask");
    if (version < 22) for (const auto& effect : clip.effects) check(effect.kind != "chromaKey");
    if (version < 23) for (const auto& effect : clip.effects) check(!isSequenceImageFilter(effect.kind));
    if (version < 24) for (const auto& effect : clip.effects) check(effect.kind != "stabilize" && effect.kind != "trackedMask");
    if (version >= 18) clip.retime = readSequenceVideoRetime(v["retime"]);
    return clip;
}
QJsonObject audioMap(const SequenceAudioClip& clip, int version)
{
    QJsonObject result{{"id", clip.id}, {"dialogueId", clip.dialogueId}, {"soundCueId", clip.soundCueId}, {"candidateId", clip.candidateId},
        {"source", sourceMap(clip.source)}, {"sourceSampleRate", clip.sourceSampleRate}, {"sourceSampleCount", clip.sourceSampleCount},
        {"sourceIn", clip.sourceIn}, {"sourceOut", clip.sourceOut}, {"startSample", clip.startSample}, {"gainDb", clip.gainDb}, {"muted", clip.muted}};
    if (version >= 12) result.insert("window", audioWindowJson(clip.window, version));
    if (version >= 27) result.insert("automation",clip.automation ? QJsonValue(sequenceAudioAutomationJson(*clip.automation)) : QJsonValue::Null);
    return result;
}
SequenceAudioClip readAudio(const QJsonValue& value, int version)
{
    const auto v = object(value);
    if (version >= 27) keys(v, {"id", "dialogueId", "soundCueId", "candidateId", "source", "sourceSampleRate", "sourceSampleCount",
             "sourceIn", "sourceOut", "startSample", "gainDb", "muted", "window", "automation"});
    else if (version >= 12) keys(v, {"id", "dialogueId", "soundCueId", "candidateId", "source", "sourceSampleRate", "sourceSampleCount",
             "sourceIn", "sourceOut", "startSample", "gainDb", "muted", "window"});
    else keys(v, {"id", "dialogueId", "soundCueId", "candidateId", "source", "sourceSampleRate", "sourceSampleCount",
             "sourceIn", "sourceOut", "startSample", "gainDb", "muted"});
    SequenceAudioClip clip;
    clip.id = string(v, "id"); clip.dialogueId = string(v, "dialogueId"); clip.soundCueId = string(v, "soundCueId");
    clip.candidateId = string(v, "candidateId"); clip.source = readSource(v["source"]);
    clip.sourceSampleRate = static_cast<int>(integer(v, "sourceSampleRate", 192000));
    clip.sourceSampleCount = integer(v, "sourceSampleCount"); clip.sourceIn = integer(v, "sourceIn");
    clip.sourceOut = integer(v, "sourceOut"); clip.startSample = integer(v, "startSample");
    check(v["gainDb"].isDouble()); clip.gainDb = v["gainDb"].toDouble(); clip.muted = boolean(v, "muted");
    if (version >= 12) clip.window = readAudioWindowJson(v["window"], version);
    if (version >= 27 && !v["automation"].isNull()) clip.automation = readSequenceAudioAutomation(v["automation"]);
    return clip;
}
}

bool encodeEditSequence(const EditSequenceDraft& sequence, QByteArray* output, QString* error)
{
    if (error) error->clear();
    if (!output) { if (error) *error = QStringLiteral("缺少剪辑版本编码的接收对象。"); return false; }
    if (!validateEditSequence(sequence, error)) return false;
    // 默认规格仍按格式 2 编码，保留既有字幕时间线摘要和历史快照的语义。
    bool extended = sequence.channels != 2;
    bool anchored = false, effects = false, retimed = false, graded = false, masked = false, keyed = false, filtered = false;
    for (const auto& track : sequence.videoTracks) for (const auto& clip : track.clips)
    {
        extended = extended || clip.timelineFrames != 0 || clip.sourceRate != sequence.frameRate;
        anchored = anchored || clip.timing.has_value();
        effects = effects || !clip.effects.isEmpty();
        retimed = retimed || clip.retime.has_value();
        for (const auto& effect : clip.effects) graded = graded || effect.kind == "colorGrade";
        for (const auto& effect : clip.effects) masked = masked || effect.kind == "mask";
        for (const auto& effect : clip.effects) keyed = keyed || effect.kind == "chromaKey";
        for (const auto& effect : clip.effects) filtered = filtered || isSequenceImageFilter(effect.kind);
    }
    bool hiddenSubtitle = false, subtitleOrigin = false, subtitleStyle = false;
    for (const auto& link : sequence.subtitleBindings) {
        hiddenSubtitle = hiddenSubtitle || !link.visible; subtitleOrigin = subtitleOrigin || link.origin.has_value();
        subtitleStyle = subtitleStyle || link.style.has_value();
    }
    bool images = false, graphicAnimation = false;
    for (const auto& track : sequence.graphicTracks) for (const auto& clip : track.clips) {
        images = images || clip.image.has_value(); graphicAnimation = graphicAnimation || clip.animation.has_value();
    }
    bool windows = false, handles = false;
    const auto scan = [&](const auto& tracks) { for (const auto& track : tracks) for (const auto& clip : track.clips) {
        windows = windows || clip.window.has_value(); handles = handles || (clip.window && clip.window->sourceHandles);
    } };
    scan(sequence.videoTracks); scan(sequence.audioTracks);
    bool motion = false;
    bool audioAutomation = false;
    bool audioEffects = false;
    for (const auto& track : sequence.audioTracks) {
        audioAutomation = audioAutomation || track.automation.has_value();
        audioEffects = audioEffects || !track.effects.isEmpty();
        for (const auto& clip : track.clips) audioAutomation = audioAutomation || clip.automation.has_value();
    }
    for (const auto& track : sequence.videoTracks) for (const auto& clip : track.clips)
        for (const auto& effect : clip.effects) motion = motion || effect.kind == "stabilize" || effect.kind == "trackedMask";
    const int version = audioEffects ? 29 : audioAutomation ? 27 : subtitleStyle ? 26 : graphicAnimation ? 25 : motion ? 24 : filtered ? 23 : keyed ? 22 : masked ? 21 : graded ? 20 : !sequence.videoTransitions.isEmpty() ? 19 : retimed ? 18 : effects ? 17 : !sequence.multicamGroups.isEmpty() ? 16 : !sequence.productionRecords.isEmpty() ? 15 : !sequence.syncGroups.isEmpty() ? 14 : handles ? 13 : windows ? 12 : !sequence.lockedIds.isEmpty() ? 11 : images ? 10 : !sequence.graphicTracks.isEmpty() ? 9 : subtitleOrigin ? 8 : hiddenSubtitle ? 7 : !sequence.groups.isEmpty() ? 6 : !sequence.annotations.isEmpty() ? 5 : anchored ? 4 : extended ? 3 : 2;
    QJsonArray videoTracks, audioTracks, subtitles;
    for (const auto& track : sequence.videoTracks) {
        QJsonArray clips; for (const auto& clip : track.clips) clips.append(videoMap(clip, version));
        videoTracks.append(QJsonObject{{"id", track.id}, {"name", track.name}, {"visible", track.visible}, {"clips", clips}});
    }
    for (const auto& track : sequence.audioTracks) {
        QJsonArray clips; for (const auto& clip : track.clips) clips.append(audioMap(clip, version));
        QJsonObject value{{"id", track.id}, {"name", track.name}, {"muted", track.muted}, {"clips", clips}};
        if (version >= 27) value.insert("automation",track.automation ? QJsonValue(audioEnvelopeJson(*track.automation)) : QJsonValue::Null);
        if (version >= 28) value.insert("effects",sequenceAudioEffectsJson(track.effects));
        audioTracks.append(value);
    }
    for (const auto& link : sequence.subtitleBindings) {
        QJsonObject value{{"id", link.id}, {"trackId", link.trackId}, {"trackRevisionId", link.trackRevisionId}, {"timelineDigest", link.timelineDigest},
            {"sourceInMilliseconds", link.sourceInMilliseconds}, {"sourceOutMilliseconds", link.sourceOutMilliseconds}, {"startSample", link.startSample}};
        if (version >= 7) value.insert("visible", link.visible);
        if (version >= 8) value.insert("origin", link.origin
            ? QJsonValue(QJsonObject{{"episodeId", link.origin->episodeId}, {"language", link.origin->language}})
            : QJsonValue(QJsonValue::Null));
        if (version >= 26) value.insert("style",link.style ? QJsonValue(sequenceSubtitleStyleJson(*link.style)) : QJsonValue::Null);
        subtitles.append(value);
    }
    QJsonObject document{{"formatVersion", version}, {"sequenceId", sequence.sequenceId}, {"versionId", sequence.versionId},
        {"revisionId", sequence.revisionId}, {"episodeId", sequence.episodeId}, {"parentVersionId", sequence.parentVersionId},
        {"name", sequence.name}, {"language", sequence.language}, {"frameRate", rateMap(sequence.frameRate)},
        {"width", sequence.width}, {"height", sequence.height}, {"sampleRate", sequence.sampleRate},
        {"videoTracks", videoTracks}, {"audioTracks", audioTracks}, {"subtitleBindings", subtitles}};
    if (version >= 3) document.insert("channels", sequence.channels);
    if (version >= 11) document.insert("lockedIds", QJsonArray::fromStringList(sequence.lockedIds));
    if (version >= 14) document.insert("syncGroups", sequenceSyncJson(sequence.syncGroups));
    if (version >= 15) document.insert("productionRecords", sequenceProductionJson(sequence.productionRecords));
    if (version >= 16) document.insert("multicamGroups", sequenceMulticamJson(sequence.multicamGroups));
    if (version >= 19) document.insert("videoTransitions", sequenceVideoTransitionsJson(sequence.videoTransitions));
    if (version >= 5) {
        QJsonArray annotations;
        for (const auto& item : sequence.annotations) annotations.append(QJsonObject{
            {"id", item.id}, {"kind", item.kind}, {"title", item.title}, {"body", item.body}, {"completed", item.completed},
            {"positionNumerator", QString::number(item.position.numerator)},
            {"positionDenominator", QString::number(item.position.denominator)}});
        document.insert("annotations", annotations);
    }
    if (version >= 6) {
        QJsonArray groups;
        for (const auto& group : sequence.groups) groups.append(QJsonObject{{"id", group.id}, {"unitId", group.unitId},
            {"name", group.name}, {"kind", group.kind}, {"sourceId", group.sourceId}, {"memberIds", QJsonArray::fromStringList(group.memberIds)}});
        document.insert("groups", groups);
    }
    if (version >= 9) document.insert("graphicTracks", sequenceGraphicsJson(sequence.graphicTracks));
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
        const auto version = integer(v, "formatVersion", 29); check(version >= 1 && version <= 29);
        if (version == 1) keys(v, {"formatVersion", "sequenceId", "versionId", "revisionId", "episodeId", "parentVersionId",
                 "name", "language", "frameRate", "width", "height", "sampleRate", "videoTracks", "audioTracks"});
        else if (version == 2) keys(v, {"formatVersion", "sequenceId", "versionId", "revisionId", "episodeId", "parentVersionId",
                 "name", "language", "frameRate", "width", "height", "sampleRate", "videoTracks", "audioTracks", "subtitleBindings"});
        else if (version >= 19) keys(v, {"formatVersion", "sequenceId", "versionId", "revisionId", "episodeId", "parentVersionId",
                 "name", "language", "frameRate", "width", "height", "sampleRate", "channels", "videoTracks", "audioTracks", "subtitleBindings", "annotations", "groups", "graphicTracks", "lockedIds", "syncGroups", "productionRecords", "multicamGroups", "videoTransitions"});
        else if (version >= 16) keys(v, {"formatVersion", "sequenceId", "versionId", "revisionId", "episodeId", "parentVersionId",
                 "name", "language", "frameRate", "width", "height", "sampleRate", "channels", "videoTracks", "audioTracks", "subtitleBindings", "annotations", "groups", "graphicTracks", "lockedIds", "syncGroups", "productionRecords", "multicamGroups"});
        else if (version >= 15) keys(v, {"formatVersion", "sequenceId", "versionId", "revisionId", "episodeId", "parentVersionId",
                 "name", "language", "frameRate", "width", "height", "sampleRate", "channels", "videoTracks", "audioTracks", "subtitleBindings", "annotations", "groups", "graphicTracks", "lockedIds", "syncGroups", "productionRecords"});
        else if (version >= 14) keys(v, {"formatVersion", "sequenceId", "versionId", "revisionId", "episodeId", "parentVersionId",
                 "name", "language", "frameRate", "width", "height", "sampleRate", "channels", "videoTracks", "audioTracks", "subtitleBindings", "annotations", "groups", "graphicTracks", "lockedIds", "syncGroups"});
        else if (version >= 11) keys(v, {"formatVersion", "sequenceId", "versionId", "revisionId", "episodeId", "parentVersionId",
                 "name", "language", "frameRate", "width", "height", "sampleRate", "channels", "videoTracks", "audioTracks", "subtitleBindings", "annotations", "groups", "graphicTracks", "lockedIds"});
        else if (version >= 9) keys(v, {"formatVersion", "sequenceId", "versionId", "revisionId", "episodeId", "parentVersionId",
                 "name", "language", "frameRate", "width", "height", "sampleRate", "channels", "videoTracks", "audioTracks", "subtitleBindings", "annotations", "groups", "graphicTracks"});
        else if (version >= 6) keys(v, {"formatVersion", "sequenceId", "versionId", "revisionId", "episodeId", "parentVersionId",
                 "name", "language", "frameRate", "width", "height", "sampleRate", "channels", "videoTracks", "audioTracks", "subtitleBindings", "annotations", "groups"});
        else if (version >= 5) keys(v, {"formatVersion", "sequenceId", "versionId", "revisionId", "episodeId", "parentVersionId",
                 "name", "language", "frameRate", "width", "height", "sampleRate", "channels", "videoTracks", "audioTracks", "subtitleBindings", "annotations"});
        else keys(v, {"formatVersion", "sequenceId", "versionId", "revisionId", "episodeId", "parentVersionId",
                 "name", "language", "frameRate", "width", "height", "sampleRate", "channels", "videoTracks", "audioTracks", "subtitleBindings"});
        EditSequenceDraft sequence;
        if (version >= 19) sequence.videoTransitions = readSequenceVideoTransitions(v["videoTransitions"]);
        if (version >= 16) sequence.multicamGroups = readSequenceMulticam(v["multicamGroups"]);
        if (version >= 15) sequence.productionRecords = readSequenceProduction(array(v, "productionRecords", 10000));
        if (version >= 14) sequence.syncGroups = readSequenceSyncJson(v["syncGroups"]);
        if (version >= 11) for (const auto& locked : array(v, "lockedIds", 10256)) {
            check(locked.isString()); sequence.lockedIds.append(locked.toString());
        }
        sequence.sequenceId = string(v, "sequenceId"); sequence.versionId = string(v, "versionId");
        sequence.revisionId = string(v, "revisionId"); sequence.episodeId = string(v, "episodeId");
        sequence.parentVersionId = string(v, "parentVersionId"); sequence.name = string(v, "name"); sequence.language = string(v, "language");
        sequence.frameRate = readRate(v["frameRate"]); sequence.width = static_cast<int>(integer(v, "width", 8192));
        sequence.height = static_cast<int>(integer(v, "height", 8192)); sequence.sampleRate = static_cast<int>(integer(v, "sampleRate", 192000));
        if (version >= 3) sequence.channels = static_cast<int>(integer(v, "channels", 2));
        if (version >= 6) {
            qsizetype totalMembers = 0;
            for (const auto& entry : array(v, "groups", 2000)) {
                const auto group = object(entry); keys(group, {"id", "unitId", "name", "kind", "sourceId", "memberIds"});
                SequenceContentGroup parsed{string(group, "id"), string(group, "unitId"), string(group, "name"), string(group, "kind"), string(group, "sourceId"), {}};
                for (const auto& member : array(group, "memberIds", 20000)) {
                    check(member.isString() && ++totalMembers <= 20000); parsed.memberIds.append(member.toString());
                }
                sequence.groups.append(parsed);
            }
        }
        if (version >= 5) for (const auto& entry : array(v, "annotations", 10000)) {
            const auto item = object(entry);
            keys(item, {"id", "kind", "title", "body", "completed", "positionNumerator", "positionDenominator"});
            const auto exact = [&](const char* key) {
                const auto value = string(item, key); bool ok = false; const auto number = value.toLongLong(&ok);
                check(ok && QString::number(number) == value); return number;
            };
            sequence.annotations.append({string(item, "id"), string(item, "kind"), string(item, "title"), string(item, "body"),
                {exact("positionNumerator"), exact("positionDenominator")}, boolean(item, "completed")});
        }
        if (version >= 2) for (const auto& item : array(v, "subtitleBindings", 128)) {
            const auto link = object(item);
            if (version >= 26) keys(link, {"id", "trackId", "trackRevisionId", "timelineDigest", "sourceInMilliseconds", "sourceOutMilliseconds", "startSample", "visible", "origin", "style"});
            else if (version >= 8) keys(link, {"id", "trackId", "trackRevisionId", "timelineDigest", "sourceInMilliseconds", "sourceOutMilliseconds", "startSample", "visible", "origin"});
            else if (version >= 7) keys(link, {"id", "trackId", "trackRevisionId", "timelineDigest", "sourceInMilliseconds", "sourceOutMilliseconds", "startSample", "visible"});
            else keys(link, {"id", "trackId", "trackRevisionId", "timelineDigest", "sourceInMilliseconds", "sourceOutMilliseconds", "startSample"});
            sequence.subtitleBindings.append({string(link, "id"), string(link, "trackId"), string(link, "trackRevisionId"), string(link, "timelineDigest"),
                integer(link, "sourceInMilliseconds", 86400000), integer(link, "sourceOutMilliseconds", 86400000), integer(link, "startSample"),
                version < 7 || boolean(link, "visible")});
            if (version >= 26 && !link["style"].isNull()) sequence.subtitleBindings.last().style = readSequenceSubtitleStyle(link["style"]);
            if (version >= 8 && !link["origin"].isNull()) {
                const auto scope = object(link["origin"]); keys(scope, {"episodeId", "language"});
                sequence.subtitleBindings.last().origin = SequenceSubtitleOrigin{string(scope, "episodeId"), string(scope, "language")};
            }
        }
        qsizetype count = 0;
        for (const auto& entry : array(v, "videoTracks", 128)) {
            const auto t = object(entry); keys(t, {"id", "name", "visible", "clips"});
            SequenceVideoTrack track{string(t, "id"), string(t, "name"), boolean(t, "visible"), {}};
            for (const auto& clip : array(t, "clips", 10000)) {
                check(++count <= 10000);
                auto parsedClip = readVideo(clip, int(version));
                check(version >= 3 || parsedClip.sourceRate == sequence.frameRate);
                track.clips.append(std::move(parsedClip));
            }
            sequence.videoTracks.append(track);
        }
        for (const auto& entry : array(v, "audioTracks", 128)) {
            const auto t = object(entry);
            if (version >= 28) keys(t, {"id", "name", "muted", "clips", "automation", "effects"});
            else if (version >= 27) keys(t, {"id", "name", "muted", "clips", "automation"});
            else keys(t, {"id", "name", "muted", "clips"});
            SequenceAudioTrack track{string(t, "id"), string(t, "name"), boolean(t, "muted"), {}};
            if (version >= 27 && !t["automation"].isNull()) track.automation = readAudioEnvelope(t["automation"]);
            if (version >= 28) track.effects = readSequenceAudioEffects(t["effects"], version);
            for (const auto& clip : array(t, "clips", 10000)) { check(++count <= 10000); track.clips.append(readAudio(clip, version)); }
            sequence.audioTracks.append(track);
        }
        if (version >= 9) sequence.graphicTracks = readSequenceGraphics(array(v, "graphicTracks", 128), version >= 10, version >= 25);
        if (!validateEditSequence(sequence, error)) return false;
        *output = std::move(sequence); return true;
    } catch (const std::exception&) {
        if (error) *error = QStringLiteral("剪辑版本格式、字段类型或数据范围损坏，原记录已保留。");
        return false;
    }
}

} // 命名空间 sceneforge::project
