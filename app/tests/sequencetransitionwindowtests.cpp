#include "../src/project/sequencetransitionwindow.h"
#include "../src/project/sequencevideotransitioncodec.h"
#include "../src/project/sequencevideoretimeplan.h"
#include "../src/project/editsequenceformat.h"
#include "../src/project/editsequencecodec.h"
#include "../src/project/sequencevideotransitionplan.h"
#include "../src/project/sequencecut.h"
#include "../src/project/sequencegroups.h"
#include "../src/project/sequenceassembly.h"
#include "../src/project/sequencesplice.h"
#include "../src/project/editsequencestructure.h"
#include "../src/project/projectdraft.h"

#include <QUuid>
#include <QJsonObject>
#include <QJsonDocument>
#include <iostream>
#include <stdexcept>

using namespace sceneforge;
using namespace sceneforge::project;
namespace {
void require(bool ok, const QString& error) { if (!ok) throw std::runtime_error(error.toUtf8().toStdString()); }
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
EditSequenceDraft fixture()
{
    EditSequenceDraft s; s.sequenceId = id(); s.versionId = id(); s.revisionId = id(); s.episodeId = id();
    s.name = "转场余量"; s.language = "中文"; s.frameRate = {25, 1}; s.width = 320; s.height = 180;
    SequenceVideoClip a; a.id = id(); a.source = {id(), QString(64, 'a'), id(), 0};
    a.sourceRate = {25, 1}; a.sourceFrameCount = 100; a.sourceIn = 20; a.sourceOut = 40; a.startFrame = 5;
    auto b = a; b.id = id(); b.source.assetId = id(); b.source.sha256 = QString(64, 'b');
    b.sourceIn = 50; b.sourceOut = 70; b.startFrame = 25;
    s.videoTracks = {{id(), "画面", true, {a, b}}}; return s;
}
SequenceVideoTransition transition(const EditSequenceDraft& s)
{
    return {id(), "叠化", "dissolve", true, s.videoTracks[0].clips[0].id, s.videoTracks[0].clips[1].id,
        media::frameBoundary(3, s.frameRate), media::frameBoundary(3, s.frameRate)};
}
void sourceHandles()
{
    const auto s = fixture(), baseline = s; const auto effect = transition(s); SequenceTransitionWindow result; QString error;
    require(validateEditSequence(s, &error) && resolveSequenceTransitionWindow(s, effect, &result, &error), error);
    require(result.firstFrame == 22 && result.endFrame == 28 && result.trackId == s.videoTracks[0].id, "transition bounds changed");
    for (qint64 frame = 22; frame < 27; ++frame)
        require(sequenceVideoSourcePosition(*result.left, s.frameRate, frame - result.left->startFrame) == frame + 15, "left handle sample drifted");
    for (qint64 frame = 23; frame < 28; ++frame)
        require(sequenceVideoSourcePosition(*result.right, s.frameRate, frame - result.right->startFrame) == frame + 25, "right handle sample drifted");
    auto tight = s; tight.videoTracks[0].clips[0].sourceFrameCount = 40; tight.videoTracks[0].clips[1].sourceIn = 0;
    tight.videoTracks[0].clips[1].sourceOut = 20;
    auto shorter = effect; shorter.before = shorter.after = media::frameBoundary(1, s.frameRate);
    require(resolveSequenceTransitionWindow(tight, shorter, &result, &error), "zero-weight endpoints unnecessarily required source handles");
    shorter = effect; shorter.kind = "black";
    require(resolveSequenceTransitionWindow(tight, shorter, &result, &error), "through-black unnecessarily required overlapping source handles");
    require(s == baseline, "original source selection changed");
    std::cout << "PASS exact cut range, independent native handles, zero-weight endpoint and black-midpoint allowance\n";
}
void invalidAndFade()
{
    const auto s = fixture(); auto v = transition(s); SequenceTransitionWindow out; out.firstFrame = -777; QString error;
    for (int scenario = 0; scenario < 6; ++scenario) {
        auto broken = s; auto bad = v;
        if (scenario == 0) broken.videoTracks[0].clips[1].startFrame++;
        if (scenario == 1) broken.videoTracks[0].clips.removeLast();
        if (scenario == 2) broken.videoTracks[0].clips[0].sourceFrameCount = 40;
        if (scenario == 3) { broken.videoTracks[0].clips[1].sourceIn = 0; broken.videoTracks[0].clips[1].sourceOut = 20; }
        if (scenario == 4) bad.before = media::frameBoundary(30, s.frameRate);
        if (scenario == 5) bad.after = {0, 1}, bad.before = media::frameBoundary(1, s.frameRate);
        require(!resolveSequenceTransitionWindow(broken, bad, &out, &error) && out.firstFrame == -777 && !error.isEmpty(), "invalid transition changed receiver");
    }
    v.leftClipId.clear(); v.before = {0, 1};
    require(resolveSequenceTransitionWindow(s, v, &out, &error) && !out.left && out.firstFrame == 25 && out.endFrame == 28, "fade-in range incorrect");
    v = transition(s); v.rightClipId.clear(); v.after = {0, 1};
    require(resolveSequenceTransitionWindow(s, v, &out, &error) && !out.right && out.firstFrame == 22 && out.endFrame == 25, "fade-out range incorrect");
    std::cout << "PASS gap, missing clip, insufficient handles, range and short-duration rejection; local fades\n";
}
void reverseAndRate()
{
    auto s = fixture(); SequenceVideoRetimePlan plan; QString error;
    const auto original = s.videoTracks[0].clips[0];
    require(planSequenceVideoRetime(s, {original.id, 20, 40, {}, true, -1, 0}, &plan, &error), error); s = plan.sequence;
    const auto v = transition(s); SequenceTransitionWindow out;
    require(resolveSequenceTransitionWindow(s, v, &out, &error), error);
    for (qint64 frame = 22; frame < 27; ++frame)
        require(sequenceVideoSourcePosition(*out.left, s.frameRate, frame - out.left->startFrame) == 44 - frame, "reverse transition handle drifted");
    EditSequenceDraft converted; QStringList notices;
    require(planSequenceFormat(s, {320, 180, 2, {50, 1}}, &converted, &notices, &error)
        && resolveSequenceTransitionWindow(converted, v, &out, &error), error);
    require(out.firstFrame == 44 && out.endFrame == 56, "transition duration failed rate conversion");
    std::cout << "PASS reverse native handles and exact-time transition duration across frame rates\n";
}
void strictCodec()
{
    auto value = transition(fixture()); value.enabled = false; value.before = media::frameBoundary(7, {30000, 1001});
    const auto json = sequenceVideoTransitionsJson({value});
    require(readSequenceVideoTransitions(json) == QList<SequenceVideoTransition>{value}, "transition codec lost exact duration or disabled state");
    for (int scenario = 0; scenario < 10; ++scenario) {
        auto row = json[0].toObject();
        if (scenario == 0) row["enabled"] = 0;
        if (scenario == 1) row["extra"] = "ignored";
        if (scenario == 2) row.remove("leftClipId");
        if (scenario == 3) row["kind"] = "unknown";
        if (scenario == 4) row["rightClipId"] = row["leftClipId"];
        if (scenario >= 5) {
            auto before = row["before"].toObject();
            if (scenario == 5) before["numerator"] = 7007;
            if (scenario == 6) before["numerator"] = "07007";
            if (scenario == 7) before["denominator"] = "0";
            if (scenario == 8) before["numerator"] = "-1";
            if (scenario == 9) before["numerator"] = "9223372036854775808";
            row["before"] = before;
        }
        bool rejected = false;
        try { (void)readSequenceVideoTransitions(QJsonArray{row}); } catch (const std::invalid_argument&) { rejected = true; }
        require(rejected, "malformed transition accepted");
    }
    bool rejected = false;
    try { (void)readSequenceVideoTransitions(QJsonArray{json[0], json[0]}); } catch (const std::invalid_argument&) { rejected = true; }
    require(rejected, "duplicate transition identity accepted");
    std::cout << "PASS exact-time codec, disabled persistence, malformed fields/types/boundaries and duplicate identity rejection\n";
}
void plansAndPersistence()
{
    const auto s = fixture(); const auto value = transition(s); QString error; SequenceVideoTransitionPlan plan;
    require(planSequenceVideoTransitions(s, {value}, &plan, &error) && plan.sequence.videoTracks == s.videoTracks, error);
    const auto saved = plan.sequence; QList<ResolvedVideoTransition> resolved;
    require(resolveSequenceActiveTransitions(saved, &resolved, &error) && resolved.size() == 1, error);
    QByteArray bytes; EditSequenceDraft decoded;
    require(encodeEditSequence(saved, &bytes, &error) && decodeEditSequence(bytes, &decoded, &error) && decoded == saved, error);
    auto json = QJsonDocument::fromJson(bytes).object(); require(json["formatVersion"] == 19, "transition root format missing");
    json["formatVersion"] = 18;
    require(!decodeEditSequence(QJsonDocument(json).toJson(), &decoded, &error) && decoded == saved, "legacy format accepted transitions or changed failed receiver");
    for (const auto& lock : {s.videoTracks[0].id, value.leftClipId, value.rightClipId}) {
        auto locked = s; locked.lockedIds = {lock};
        require(!planSequenceVideoTransitions(locked, {value}, &plan, &error) && plan.sequence == saved, "locked endpoint transition applied");
    }
    auto duplicate = value; duplicate.id = id();
    require(!planSequenceVideoTransitions(saved, {value, duplicate}, &plan, &error) && plan.sequence == saved, "overlapping transitions accepted");
    auto off = value; off.enabled = false;
    require(planSequenceVideoTransitions(saved, {off}, &plan, &error)
        && resolveSequenceActiveTransitions(plan.sequence, &resolved, &error) && resolved.isEmpty(), error);
    require(planSequenceVideoTransitions(plan.sequence, {value}, &plan, &error) && plan.sequence == saved, "re-enable did not restore original transition");
    auto missing = saved; missing.videoTracks[0].clips.clear();
    auto other = value; other.id = id(); other.leftClipId = id(); other.rightClipId = id();
    missing.videoTransitions.append(other);
    require(validateEditSequence(missing, &error) && !resolveSequenceActiveTransitions(missing, &resolved, &error), "missing endpoints were silently accepted for rendering");
    require(planSequenceVideoTransitions(missing, {off, other}, &plan, &error), "unrelated stale transition blocked incremental disabling");
    auto wrongType = s; auto bad = value; bad.leftClipId = s.videoTracks[0].id; wrongType.videoTransitions = {bad};
    require(!validateEditSequence(wrongType, &error), "transition accepted track identity as a clip");
    std::cout << "PASS format19 roundtrip/legacy rejection, locks, overlapping ranges, disable/restore and incremental stale repair\n";
}
void editsAndCopies()
{
    auto s = fixture(); s.videoTransitions = {transition(s)}; QString error; SequenceCutPlan cut;
    const auto first = s.videoTracks[0].clips[0].id;
    require(planSequenceCut(s, {"split", first, {}, 15}, &cut, &error), error);
    const auto tail = cut.sequence.videoTracks[0].clips[1].id;
    require(cut.sequence.videoTransitions[0].leftClipId == tail, "split lost outgoing edge identity");
    SequenceCutPlan joined;
    require(planSequenceCut(cut.sequence, {"merge", first, tail, 0}, &joined, &error)
        && joined.sequence.videoTransitions == s.videoTransitions, "merge failed to restore outer transition");
    const auto& restored = joined.sequence.videoTracks[0].clips[0];
    require(sequenceVideoFrameCount(restored, s.frameRate) == 20, "merge changed duration");
    for (qint64 frame = 0; frame < 20; ++frame)
        require(sequenceVideoSourcePosition(restored, s.frameRate, frame) == 20 + frame, "merge changed native samples");
    auto inner = s.videoTransitions[0]; inner.id = id(); inner.leftClipId = first; inner.rightClipId = tail;
    inner.before = inner.after = media::frameBoundary(2, s.frameRate); cut.sequence.videoTransitions.append(inner);
    require(planSequenceCut(cut.sequence, {"merge", first, tail, 0}, &joined, &error)
        && joined.sequence.videoTransitions == s.videoTransitions, "merge moved an internal transition to an outer edge");
    const auto unit = id(); s.groups = {{unit, id(), "完整单元", "custom", {}, {first, s.videoTracks[0].clips[1].id}}};
    auto target = fixture(); target.videoTracks.clear(); EditSequenceDraft copy; QStringList notices;
    require(reuseSequenceGroup(s, unit, target, 100, &copy, &notices, &error), error);
    require(copy.videoTransitions.size() == 1 && copy.videoTransitions[0].id != s.videoTransitions[0].id
        && copy.videoTransitions[0].leftClipId == copy.videoTracks[0].clips[0].id
        && copy.videoTransitions[0].rightClipId == copy.videoTracks[0].clips[1].id, "group copy did not remap transition identities");
    QList<ResolvedVideoTransition> ready; require(resolveSequenceActiveTransitions(copy, &ready, &error) && ready[0].window.firstFrame == 117, error);
    s.groups[0].memberIds = {first};
    require(reuseSequenceGroup(s, unit, target, 100, &copy, &notices, &error) && copy.videoTransitions.isEmpty(), "partial group retained dangling transition");
    ProjectDraft draft; draft.editSequences = {s}; const auto episode = id();
    copyEpisodeEditSequences(&draft, s.episodeId, episode, {}, {}, {}, {}, {}, {}, {});
    require(draft.editSequences.size() == 2, "episode copy missing");
    const auto& episodeCopy = draft.editSequences[1];
    require(episodeCopy.videoTransitions[0].id != s.videoTransitions[0].id
        && episodeCopy.videoTransitions[0].leftClipId == episodeCopy.videoTracks[0].clips[0].id
        && episodeCopy.videoTransitions[0].rightClipId == episodeCopy.videoTracks[0].clips[1].id
        && validateEditSequence(episodeCopy, &error), error);
    std::cout << "PASS split/merge boundary transfer, internal transition removal, full/partial unit and episode copies\n";
}
void assemblyAndRipple()
{
    auto s = fixture(); const auto a = s.videoTracks[0].clips[0].id, b = s.videoTracks[0].clips[1].id, track = s.videoTracks[0].id;
    auto pair = transition(s), fadeIn = pair, fadeOut = pair;
    fadeIn.id = id(); fadeIn.leftClipId.clear(); fadeIn.rightClipId = a; fadeIn.before = {0, 1};
    fadeOut.id = id(); fadeOut.rightClipId.clear(); fadeOut.after = {0, 1};
    s.videoTransitions = {pair, fadeIn, fadeOut};
    SequenceAssemblyPlan plan; QString error;
    require(planSequenceAssembly(s, {"insert", b, track, {}, 5, 2, 15, false, {}}, &plan, &error), error);
    const auto tail = plan.sequence.videoTracks[0].clips[1].id;
    require(tail != a && plan.sequence.videoTransitions[0].leftClipId == tail
        && plan.sequence.videoTransitions[1].rightClipId == a && plan.sequence.videoTransitions[2].leftClipId == tail,
        "insert moved outgoing transition onto the internal cut");
    require(planSequenceAssembly(s, {"overwrite", b, track, {}, 5, 2, 15, false, {}}, &plan, &error), error);
    require(plan.sequence.videoTransitions[0].leftClipId == plan.sequence.videoTracks[0].clips[1].id,
        "middle overwrite lost outgoing transition");
    require(planSequenceAssembly(s, {"overwrite", b, track, {}, 5, 5, 20, false, {}}, &plan, &error)
        && plan.sequence.videoTransitions.size() == 1 && plan.sequence.videoTransitions[0].id == fadeIn.id
        && plan.notices.join(' ').contains(QStringLiteral("一并移除")), "overwritten outer edge silently kept transition");
    require(planSequenceAssembly(s, {"copy", a, track, {}, 0, 20, 50, false, {}}, &plan, &error), error);
    require(plan.sequence.videoTransitions.size() == 5
        && plan.sequence.videoTransitions[3].rightClipId == plan.placedClipId
        && plan.sequence.videoTransitions[4].leftClipId == plan.placedClipId,
        "whole clip copy did not keep independent fades");
    require(planSequenceAssembly(s, {"copy", a, track, {}, 5, 10, 50, false, {}}, &plan, &error)
        && plan.sequence.videoTransitions.size() == 3, "middle selection inherited unrelated outer fades");
    for (bool insert : {true, false}) {
        auto rippled = s; QStringList notices;
        spliceSequenceRange(&rippled, false, 15, 17, insert, {track}, {}, "test-ripple", &notices);
        require(validateEditSequence(rippled, &error), error);
        require(rippled.videoTransitions[0].leftClipId == rippled.videoTracks[0].clips[1].id
            && rippled.videoTransitions[1].rightClipId == a, "ripple lost original outer edges");
    }
    std::cout << "PASS insert/overwrite/ripple outer edges, explicit removed-edge notices and selected-range independent fades\n";
}
}
int main()
{
    try { sourceHandles(); invalidAndFade(); reverseAndRate(); strictCodec(); plansAndPersistence(); editsAndCopies(); assemblyAndRipple(); return 0; }
    catch (const std::exception& failure) { std::cerr << failure.what() << '\n'; return 1; }
}
