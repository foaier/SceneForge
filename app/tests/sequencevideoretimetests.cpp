#include "../src/project/sequencevideoretimeplan.h"
#include "../src/project/sequencecut.h"
#include "../src/project/sequencehandles.h"
#include "../src/project/editsequenceformat.h"
#include "../src/project/editsequencecodec.h"
#include "../src/project/sequencesyncplan.h"
#include "../src/project/sequencesync.h"
#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QUuid>
#include <iostream>
#include <source_location>
#include <stdexcept>

using namespace sceneforge;
using namespace sceneforge::project;
namespace {
void require(bool ok, const QString& text, std::source_location at = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(at.line()) + ": " + text).toStdString()); }
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
EditSequenceDraft fixture(media::FrameRate rate = {25, 1}, media::FrameRate sourceRate = {25, 1})
{
    EditSequenceDraft s; s.sequenceId = id(); s.versionId = id(); s.revisionId = id(); s.episodeId = id();
    s.name = "时间重映射"; s.language = "中文"; s.frameRate = rate; s.width = 320; s.height = 180;
    SequenceVideoClip c; c.id = id(); c.source = {id(), QString(64, 'a'), id(), 0}; c.sourceRate = sourceRate;
    c.sourceFrameCount = 200; c.sourceIn = 30; c.sourceOut = 150; c.startFrame = 10;
    c.effects = {defaultSequenceVideoEffect("transform", 200, id())};
    c.effects[0].parameters["x"].keys = {{0, 0, "linear"}, {199, 1, "linear"}};
    s.videoTracks = {{id(), "画面", true, {c}}};
    SequenceAudioClip audio; audio.id = id(); audio.source = {id(), QString(64, 'b'), id(), 0};
    audio.sourceSampleCount = audio.sourceOut = 480000; s.audioTracks = {{id(), "原声音", false, {audio}}};
    return s;
}
SequenceVideoRetimeRequest request(const EditSequenceDraft& s, media::PlaybackSpeed speed = {}, bool reverse = false)
{
    const auto& c = s.videoTracks[0].clips[0]; return {c.id, c.sourceIn, c.sourceOut, speed, reverse};
}
void speedMatrix()
{
    QString error;
    for (const auto timeline : {media::FrameRate{25, 1}, {50, 1}, {30000, 1001}})
        for (const auto native : {media::FrameRate{24000, 1001}, {25, 1}, {60000, 1001}})
            for (const auto speed : {media::PlaybackSpeed{1, 16}, {2, 3}, {3, 2}, {16, 1}})
                for (bool reversed : {false, true}) {
                    const auto s = fixture(timeline, native); SequenceVideoRetimePlan plan;
                    require(planSequenceVideoRetime(s, request(s, speed, reversed), &plan, &error), error);
                    const auto& c = plan.sequence.videoTracks[0].clips[0];
                    const auto numerator = 120LL * native.denominator * timeline.numerator * speed.denominator;
                    const auto denominator = qint64(native.numerator) * timeline.denominator * speed.numerator;
                    const auto expectedLength = (numerator + denominator - 1) / denominator;
                    require(sequenceVideoFrameCount(c, timeline) == expectedLength && c.startFrame == 10
                        && plan.sequence.audioTracks == s.audioTracks && c.effects == s.videoTracks[0].clips[0].effects, "length or unrelated contents changed");
                    for (qint64 frame = 0; frame < expectedLength; ++frame) {
                        const auto sourceOffset = frame * timeline.denominator * native.numerator * speed.numerator
                            / (qint64(timeline.numerator) * native.denominator * speed.denominator);
                        const auto expected = reversed ? std::max<qint64>(30, 149 - sourceOffset) : std::min<qint64>(149, 30 + sourceOffset);
                        require(sequenceVideoSourcePosition(c, timeline, frame) == expected, "independent forward/reverse sampling mismatch");
                    }
                }
    std::cout << "PASS independent mixed-rate speed/reverse frame selection and unchanged audio/effects\n";
}
void editContinuity()
{
    auto s = fixture({50, 1}, {24000, 1001}); SequenceVideoRetimePlan retimed; QString error;
    require(planSequenceVideoRetime(s, request(s, {3, 2}, true), &retimed, &error), error); s = retimed.sequence;
    const auto& original = s.videoTracks[0].clips[0]; const auto length = sequenceVideoFrameCount(original, s.frameRate);
    SequenceCutPlan split;
    require(planSequenceCut(s, {"split", original.id, {}, 10 + length / 2}, &split, &error), error);
    for (qint64 offset = 0; offset < length; ++offset) {
        const auto& piece = split.sequence.videoTracks[0].clips[offset < length / 2 ? 0 : 1];
        require(sequenceVideoSourcePosition(piece, s.frameRate, 10 + offset - piece.startFrame)
            == sequenceVideoSourcePosition(original, s.frameRate, offset), "split changed retiming phase");
    }
    SequenceCutPlan merged; require(planSequenceCut(split.sequence, {"merge", original.id, split.sequence.videoTracks[0].clips[1].id, 0}, &merged, &error), error);
    require(merged.sequence.videoTracks == s.videoTracks, "merge changed retimed source range");
    auto part = split.sequence.videoTracks[0].clips[1]; const auto before = part;
    positionSequenceClip(&part, part.startFrame + 100, s.frameRate);
    for (qint64 i = 0; i < sequenceVideoFrameCount(part, s.frameRate); ++i)
        require(sequenceVideoSourcePosition(part, s.frameRate, i) == sequenceVideoSourcePosition(before, s.frameRate, i), "move changed retiming phase");
    auto converted = s; QStringList notices;
    for (const auto rate : {media::FrameRate{25, 1}, {30000, 1001}, {50, 1}}) {
        EditSequenceDraft next;
        require(planSequenceFormat(converted, {320, 180, 2, rate}, &next, &notices, &error), error); converted = next;
    }
    require(converted.videoTracks == s.videoTracks, "repeated rate changes drifted retimed window");
    auto trimmed = original; trimmed = trimSequenceClip(trimmed, {8, 10 + length + 2}, s.frameRate);
    auto extended = s; extended.videoTracks[0].clips[0] = trimmed;
    require(validateEditSequence(extended, &error), error);
    require(sequenceVideoSourcePosition(trimmed, s.frameRate, 0) > 149, "reverse source handle before origin not read");
    auto edge = fixture(); edge.videoTracks[0].clips[0].sourceOut = 200;
    require(planSequenceVideoRetime(edge, request(edge, {}, true), &retimed, &error), error);
    edge = retimed.sequence; edge.videoTracks[0].clips[0] = trimSequenceClip(edge.videoTracks[0].clips[0], {9, 180}, edge.frameRate);
    require(!validateEditSequence(edge, &error), "reverse handle outside source accepted");
    std::cout << "PASS split/merge/move/rate-change continuity and both reverse source-handle boundaries\n";
}
void freezeAndProtection()
{
    const auto original = fixture(); auto values = request(original); values.freezeFrame = 87; values.freezeDuration = 61;
    SequenceVideoRetimePlan plan; QString error;
    require(planSequenceVideoRetime(original, request(original), &plan, &error) && plan.sequence == original, "unchanged normal speed created a new sampling window");
    require(planSequenceVideoRetime(original, values, &plan, &error), error);
    const auto& clip = plan.sequence.videoTracks[0].clips[0];
    for (qint64 frame = 0; frame < 61; ++frame) require(sequenceVideoSourcePosition(clip, {25, 1}, frame) == 87, "freeze frame changed");
    SequenceCutPlan split;
    require(planSequenceCut(plan.sequence, {"split", clip.id, {}, 40}, &split, &error), error);
    require(sequenceVideoSourcePosition(split.sequence.videoTracks[0].clips[1], {25, 1}, 10) == 87, "freeze split changed frame");
    auto locked = original; locked.lockedIds = {locked.videoTracks[0].id}; const auto unchanged = plan.sequence;
    require(!planSequenceVideoRetime(locked, values, &plan, &error) && plan.sequence == unchanged, "locked retime wrote output");
    for (int invalid = 0; invalid < 6; ++invalid) {
        auto bad = values;
        if (invalid == 0) bad.freezeFrame = 150;
        if (invalid == 1) bad.freezeDuration = 0;
        if (invalid == 2) bad.speed = {2, 1};
        if (invalid == 3) bad.reverse = true;
        if (invalid == 4) bad.freezeDuration = 86400LL * 25;
        if (invalid == 5) bad.sourceOut = 201;
        require(!planSequenceVideoRetime(original, bad, &plan, &error) && plan.sequence == unchanged, "invalid freeze changed output");
    }
    auto collision = original; auto next = collision.videoTracks[0].clips[0]; next.id = id(); next.startFrame = 130;
    collision.videoTracks[0].clips.append(next);
    require(!planSequenceVideoRetime(collision, request(collision, {1, 2}), &plan, &error) && plan.sequence == unchanged, "retiming overwrote adjacent clip");
    std::cout << "PASS fixed native frame, split freeze, locks, invalid speed/range/duration, collision and atomic rejection\n";
}
void codecAndSync()
{
    auto s = fixture(); SequenceSyncPlan sync; QString error;
    const auto clipId = s.videoTracks[0].clips[0].id, audioId = s.audioTracks[0].clips[0].id;
    require(planSequenceSynchronization(s, {"create", {}, "同步", audioId, {clipId, audioId}}, &sync, &error), error);
    s = sync.sequence; SequenceVideoRetimePlan plan;
    require(planSequenceVideoRetime(s, request(s, {3, 2}), &plan, &error), error);
    const auto states = sequenceSyncStates(plan.sequence, plan.sequence.syncGroups[0]);
    require(states[0].status == "retimed", "retimed clip incorrectly claims constant synchronization");
    require(!planSequenceSynchronization(plan.sequence, {"rebase", plan.sequence.syncGroups[0].id, "同步", audioId, {clipId, audioId}}, &sync, &error), "retimed sync was silently rebased");
    QByteArray bytes; require(encodeEditSequence(plan.sequence, &bytes, &error), error);
    const auto object = QJsonDocument::fromJson(bytes).object(); require(object["formatVersion"] == 18, "retime format missing");
    EditSequenceDraft decoded; require(decodeEditSequence(bytes, &decoded, &error) && decoded == plan.sequence, error);
    for (int invalid = 0; invalid < 5; ++invalid) {
        auto modified = object;
        auto tracks = modified["videoTracks"].toArray(); auto track = tracks[0].toObject(); auto clips = track["clips"].toArray();
        auto clip = clips[0].toObject(); auto retime = clip["retime"].toObject();
        if (invalid == 0) modified["formatVersion"] = 17;
        if (invalid == 1) retime["extra"] = 1;
        if (invalid == 2) retime["numerator"] = 1.5;
        if (invalid == 3) retime["reverse"] = 1;
        if (invalid == 4) retime["freezeFrame"] = -2;
        clip["retime"] = retime; clips[0] = clip; track["clips"] = clips; tracks[0] = track; modified["videoTracks"] = tracks;
        require(!decodeEditSequence(QJsonDocument(modified).toJson(), &decoded, &error) && decoded == plan.sequence, "malformed retime changed decode receiver");
    }
    require(planSequenceVideoRetime(plan.sequence, request(plan.sequence), &plan, &error), error);
    require(!plan.sequence.videoTracks[0].clips[0].retime && sequenceSyncStates(plan.sequence, plan.sequence.syncGroups[0])[0].status == "aligned", "normal-speed restore did not recover synchronization basis");
    std::cout << "PASS strict format18/legacy isolation, invalid decoder atomicity, retimed sync warning and normal restore\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    try { speedMatrix(); editContinuity(); freezeAndProtection(); codecAndSync(); return 0; }
    catch (const std::exception& failure) { std::cerr << failure.what() << '\n'; return 1; }
}
