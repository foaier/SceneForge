#include "../src/project/editsequencecodec.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>
#include <functional>
#include <iostream>
#include <limits>
#include <source_location>
#include <stdexcept>

using namespace sceneforge;
using namespace sceneforge::project;
namespace {
void require(bool value, const char* message, std::source_location where = std::source_location::current())
{ if (!value) throw std::runtime_error(std::to_string(where.line()) + ": " + message); }
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
SequenceSource source() { return {id(), QString(64, 'a'), id(), 0}; }
EditSequenceDraft fixture()
{
    EditSequenceDraft s;
    s.sequenceId = id(); s.versionId = id(); s.revisionId = id(); s.episodeId = id();
    s.name = QStringLiteral("第一版实际剪辑"); s.language = QStringLiteral("中文"); s.frameRate = {30000, 1001};
    SequenceVideoClip a{id(), id(), source(), s.frameRate, 120, 7, 37, 0};
    SequenceVideoClip b{id(), id(), source(), s.frameRate, 120, 50, 70, 30};
    s.videoTracks.append({id(), QStringLiteral("画面"), true, {a, b}});
    SequenceAudioClip voice;
    voice.id = id(); voice.dialogueId = id(); voice.candidateId = id(); voice.source = source();
    voice.sourceSampleRate = 44100; voice.sourceSampleCount = 441000;
    voice.sourceIn = 173; voice.sourceOut = 44273; voice.startSample = 1602;
    s.audioTracks.append({id(), QStringLiteral("对白"), false, {voice}});
    return s;
}
void clocks()
{
    using media::FrameTime;
    require(FrameTime({60000, 2002}).rate() == media::FrameRate{30000, 1001}, "frame rate not normalized");
    const FrameTime film({24000, 1001}), ntsc({30000, 1001}), high({60000, 1001});
    require(film.sampleAt(9188, 48000) == 18394376, "long film boundary");
    require(ntsc.sampleAt(1, 48000) == 1602 && ntsc.sampleAt(2, 48000) == 3203
        && ntsc.sampleAt(3, 48000) == 4805 && ntsc.sampleAt(13453, 48000) == 21546325, "fractional NTSC boundaries");
    require(high.sampleAt(26907, 48000) == 21547126, "long high frame rate boundary");
    for (const auto rate : {media::FrameRate{24000, 1001}, media::FrameRate{30000, 1001}, media::FrameRate{60000, 1001}}) {
        const FrameTime clock(rate);
        for (const int sampleRate : {8000, 44100, 48000, 96000, 192000}) {
            require(clock.sampleAt(rate.numerator, sampleRate) == qint64(rate.denominator) * sampleRate, "whole rational cycle drift");
            for (const qint64 frame : {0LL, 1LL, 13453LL, qint64(clock.maximumFrame() - 1)}) {
                const auto begin = clock.sampleAt(frame, sampleRate), end = clock.sampleAt(frame + 1, sampleRate);
                require(clock.frameAtSample(begin, sampleRate) == frame && clock.frameAtSample(end - 1, sampleRate) == frame,
                    "half-open sample interval selected wrong frame");
            }
        }
    }
    require(FrameTime::resampledLength(44100, 44100, 48000) == 48000
        && FrameTime::resampledLength(1, 44100, 48000) == 2
        && FrameTime::resampledLength(0, 44100, 48000) == 0, "resampled extent rounding");
    const QList<std::function<void()>> invalid{
        [] { media::FrameTime time({0, 1}); }, [] { media::FrameTime time({25, 0}); },
        [] { media::FrameTime time({std::numeric_limits<int>::max(), 1}); },
        [&] { ntsc.sampleAt(-1, 48000); }, [&] { ntsc.sampleAt(std::numeric_limits<qint64>::max(), 48000); },
        [&] { ntsc.frameAtSample(ntsc.sampleAt(ntsc.maximumFrame(), 48000), 48000); },
        [] { FrameTime::resampledLength(std::numeric_limits<qint64>::max(), 48000, 48000); }};
    for (const auto& operation : invalid) {
        bool rejected = false; try { operation(); } catch (const std::exception&) { rejected = true; }
        require(rejected, "invalid or overflowing clock accepted");
    }
}
void edits()
{
    QString error;
    const auto baseline = fixture();
    require(validateEditSequence(baseline, &error), qPrintable(error));
    auto changed = baseline;
    auto clips = changed.videoTracks[0].clips;
    clips[0].sourceIn = 8; clips[0].startFrame = 1;
    require(replaceSequenceVideoClips(&changed, baseline.revisionId, changed.videoTracks[0].id, clips, &error), qPrintable(error));
    require(changed.versionId == baseline.versionId && changed.revisionId != baseline.revisionId
        && changed.videoTracks[0].clips[0].id == baseline.videoTracks[0].clips[0].id
        && changed.audioTracks == baseline.audioTracks, "edit changed unrelated sound/identity");
    const auto saved = changed;
    require(!replaceSequenceVideoClips(&changed, baseline.revisionId, changed.videoTracks[0].id, baseline.videoTracks[0].clips, &error)
        && changed == saved && !error.isEmpty(), "stale edit overwrote latest version");
    clips[0].startFrame = 2;
    require(!replaceSequenceVideoClips(&changed, saved.revisionId, changed.videoTracks[0].id, clips, &error)
        && changed == saved, "same-track overlap changed version");
    require(replaceSequenceVideoClips(&changed, saved.revisionId, changed.videoTracks[0].id, changed.videoTracks[0].clips, &error)
        && changed == saved && error.isEmpty(), "no-op created revision or kept old error");
    EditSequenceDraft fork;
    require(!forkEditSequenceVersion(changed, QStringLiteral("不能覆盖原版"), &changed, &error)
        && changed == saved, "fork overwrote its source");
    require(forkEditSequenceVersion(changed, QStringLiteral("第二版"), &fork, &error), qPrintable(error));
    require(fork.sequenceId == saved.sequenceId && fork.versionId != saved.versionId && fork.revisionId != saved.revisionId
        && fork.parentVersionId == saved.versionId && fork.videoTracks == saved.videoTracks, "fork identity mismatch");
    auto audio = fork.audioTracks[0].clips;
    audio[0].sourceIn += 17; audio[0].sourceOut -= 10; audio[0].startSample += 29; audio[0].gainDb = -6;
    require(replaceSequenceAudioClips(&fork, fork.revisionId, fork.audioTracks[0].id, audio, &error), qPrintable(error));
    require(changed == saved && fork.audioTracks != saved.audioTracks, "fork audio edited original version");
    auto layered = baseline;
    auto track = layered.videoTracks[0]; track.id = id();
    for (auto& clip : track.clips) clip.id = id();
    layered.videoTracks.append(track);
    auto overlapping = layered.audioTracks[0].clips[0]; overlapping.id = id();
    layered.audioTracks[0].clips.append(overlapping);
    require(validateEditSequence(layered, &error), "independent video layers/audio overlap rejected");
    const QList<std::function<void(EditSequenceDraft&)>> corrupt{
        [](auto& s) { s.revisionId = s.versionId; }, [](auto& s) { s.videoTracks[0].clips[1].id = s.videoTracks[0].clips[0].id; },
        [](auto& s) { s.videoTracks[0].clips[0].sourceOut = 121; }, [](auto& s) { s.videoTracks[0].clips[0].sourceRate = {25, 1}; },
        [](auto& s) { s.frameRate = {60000, 2002}; }, [](auto& s) { s.videoTracks[0].clips[0].startFrame = std::numeric_limits<qint64>::max(); },
        [](auto& s) { s.audioTracks[0].clips[0].sourceOut = std::numeric_limits<qint64>::max(); },
        [](auto& s) { s.audioTracks[0].clips[0].startSample = std::numeric_limits<qint64>::max(); },
        [](auto& s) { s.audioTracks[0].clips[0].gainDb = std::numeric_limits<double>::quiet_NaN(); },
        [](auto& s) { s.audioTracks[0].clips[0].soundCueId = id(); }, [](auto& s) { s.audioTracks[0].clips[0].candidateId.clear(); },
        [](auto& s) { s.audioTracks[0].clips[0].source.sha256 = QString(64, 'z'); }};
    for (const auto& mutate : corrupt) { auto s = baseline; mutate(s); require(!validateEditSequence(s, &error) && !error.isEmpty(), "corrupt sequence accepted"); }
}
void projectScaleBoundaries()
{
    QString error; auto maximum = fixture(); auto clip = maximum.videoTracks[0].clips[0];
    clip.shotId.clear(); clip.sourceIn = 0; clip.sourceOut = 1; clip.timelineFrames = 1; clip.timing.reset(); clip.window.reset();
    maximum.videoTracks[0].clips.clear(); maximum.videoTracks[0].clips.reserve(9999);
    for (int index = 0; index < 9999; ++index) {
        clip.id = id(); clip.startFrame = qint64(index) * 2; maximum.videoTracks[0].clips.append(clip);
    }
    for (int index = 0; index < 126; ++index)
        maximum.audioTracks.append({id(), QStringLiteral("空声音轨 %1").arg(index), false, {}});
    require(maximum.videoTracks.size() + maximum.audioTracks.size() + maximum.graphicTracks.size() == 128
        && validateEditSequence(maximum, &error), qPrintable(error));
    QByteArray bytes; EditSequenceDraft decoded;
    require(encodeEditSequence(maximum, &bytes, &error) && decodeEditSequence(bytes, &decoded, &error)
        && decoded == maximum, qPrintable(error));

    auto tooManyClips = maximum; clip.id = id(); clip.startFrame = 19998; tooManyClips.videoTracks[0].clips.append(clip);
    require(!validateEditSequence(tooManyClips, &error) && !error.isEmpty(), "10001 media clips accepted");
    auto tooManyTracks = maximum; tooManyTracks.audioTracks.append({id(), QStringLiteral("超出范围"), false, {}});
    require(!validateEditSequence(tooManyTracks, &error) && !error.isEmpty(), "129 media/graphic tracks accepted");
    std::cout << "PASS maximum 128-track/10000-clip sequence validates and round-trips; 129 tracks/10001 clips are rejected\n";
}
void codec()
{
    const auto original = fixture(); QString error; QByteArray encoded;
    require(encodeEditSequence(original, &encoded, &error), qPrintable(error));
    EditSequenceDraft decoded;
    require(decodeEditSequence(encoded, &decoded, &error) && decoded == original, "sequence roundtrip differs");
    const auto json = QJsonDocument::fromJson(encoded).object();
    const QList<std::function<void(QJsonObject&)>> mutations{
        [](auto& o) { o["formatVersion"] = 3; }, [](auto& o) { o["startMilliseconds"] = 0; },
        [](auto& o) { o.remove("sequenceId"); }, [](auto& o) { o["width"] = "1920"; },
        [](auto& o) { o["height"] = 1080.5; }, [](auto& o) { o["sampleRate"] = true; },
        [](auto& o) { auto tracks = o["audioTracks"].toArray(); auto track = tracks[0].toObject(); auto clips = track["clips"].toArray();
            auto clip = clips[0].toObject(); clip["sourceIn"] = 1.5; clips[0] = clip; track["clips"] = clips; tracks[0] = track; o["audioTracks"] = tracks; },
        [](auto& o) { auto tracks = o["videoTracks"].toArray(); auto track = tracks[0].toObject(); auto clips = track["clips"].toArray();
            auto clip = clips[0].toObject(); clip["path"] = "unexpected external file"; clips[0] = clip; track["clips"] = clips; tracks[0] = track; o["videoTracks"] = tracks; }};
    for (const auto& mutate : mutations) {
        auto changed = json; mutate(changed);
        require(!decodeEditSequence(QJsonDocument(changed).toJson(), &decoded, &error) && decoded == original && !error.isEmpty(), "bad exchange changed caller state");
    }
    for (const auto& malformed : {QByteArray("[]"), QByteArray("{broken"), QByteArray("\xff"), QByteArray(16 * 1024 * 1024 + 1, ' ')})
        require(!decodeEditSequence(malformed, &decoded, &error) && decoded == original, "malformed/oversized exchange accepted");
    auto broken = original; broken.versionId.clear();
    const auto previous = encoded;
    require(!encodeEditSequence(broken, &encoded, &error) && encoded == previous, "invalid model replaced encoded data");

    auto withLimiter = original;
    auto limiter = defaultSequenceAudioEffect("limiter", id());
    withLimiter.audioTracks[0].effects.append(limiter);
    require(encodeEditSequence(withLimiter, &encoded, &error), qPrintable(error));
    auto legacy = QJsonDocument::fromJson(encoded).object();
    legacy["formatVersion"] = 28;
    auto tracks = legacy["audioTracks"].toArray(); auto track = tracks[0].toObject();
    auto effects = track["effects"].toArray(); auto effect = effects[0].toObject();
    auto parameters = effect["parameters"].toObject(); parameters.remove("attackMs"); parameters.remove("releaseMs");
    parameters["knee"] = .25; effect["parameters"] = parameters; effects[0] = effect;
    track["effects"] = effects; tracks[0] = track; legacy["audioTracks"] = tracks;
    require(decodeEditSequence(QJsonDocument(legacy).toJson(), &decoded, &error), qPrintable(error));
    const auto migrated = decoded.audioTracks[0].effects[0];
    require(migrated.parameters.value("attackMs") == 5 && migrated.parameters.value("releaseMs") == 50
        && !migrated.parameters.contains("knee"), "legacy format 28 limiter parameters did not migrate to lookahead defaults");
}
}
int main(int argc, char** argv)
{
    QCoreApplication application(argc, argv);
    try { clocks(); edits(); projectScaleBoundaries(); codec(); std::cout << "PASS exact sequence clocks, edits, version isolation and strict exchange\n"; return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
