#include "../src/project/sequencemulticamplan.h"
#include "../src/project/sequencemulticam.h"
#include "../src/project/sequencesyncplan.h"
#include "../src/project/sequencecut.h"
#include "../src/project/sequencefineedit.h"
#include "../src/project/sequencecliprange.h"
#include "../src/project/sequencegroups.h"
#include "../src/project/editsequencecodec.h"
#include "../src/project/editsequencestructure.h"
#include "../src/project/sequenceproductioncontext.h"
#include "../src/project/projectdraft.h"
#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QUuid>
#include <algorithm>
#include <iostream>
#include <source_location>
#include <stdexcept>

using namespace sceneforge;
using namespace sceneforge::project;
namespace {
void require(bool ok, const QString& text, std::source_location at = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(at.line()) + ": " + text).toStdString()); }
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
EditSequenceDraft sample()
{
    EditSequenceDraft s; s.sequenceId = id(); s.versionId = id(); s.revisionId = id(); s.episodeId = id();
    s.name = "五路多机位"; s.language = "中文"; s.frameRate = {60000, 1001};
    const QList<media::FrameRate> rates{{24000, 1001}, {30000, 1001}, {25, 1}, {50, 1}, {60000, 1001}};
    QStringList cameras;
    for (int index = 0; index < 5; ++index) {
        SequenceVideoClip v; v.id = id(); v.source = {id(), QString(64, QChar('a' + index)), id(), index};
        v.sourceRate = rates[index]; v.sourceFrameCount = 1000; v.sourceIn = 7 + index; v.sourceOut = 150 + index;
        v.startFrame = 3 + index * 2; cameras.append(v.id); s.videoTracks.append({id(), QString::number(index + 1), true, {v}});
    }
    SequenceAudioClip a; a.id = id(); a.source = {id(), QString(64, 'f'), id(), 0};
    a.sourceSampleRate = 44100; a.sourceSampleCount = 441000; a.sourceIn = 19; a.sourceOut = 220519; a.startSample = 1777;
    s.audioTracks = {{id(), "同步声音", false, {a}}};
    SequenceSyncPlan sync; QString error;
    require(planSequenceSynchronization(s, {"create", {}, "已人工确认", a.id, cameras + QStringList{a.id}}, &sync, &error), error);
    return sync.sequence;
}
SequenceMulticamRequest createRequest(const EditSequenceDraft& s)
{
    QStringList cameras; for (const auto& track : s.videoTracks) cameras.append(track.clips[0].id);
    return {"create", {}, "机位组合", s.syncGroups[0].id, s.audioTracks[0].clips[0].id, cameras, {}};
}
SequenceMulticamPlan apply(const EditSequenceDraft& s, const SequenceMulticamRequest& request)
{ QString error; SequenceMulticamPlan result; require(planSequenceMulticam(s, request, &result, &error), error); return result; }
SequenceMulticamRequest selectRequest(const EditSequenceDraft& s, int camera, qint64 first, qint64 end)
{ const auto& g = s.multicamGroups[0]; return {"select", g.id, {}, {}, {}, {}, g.cameraIds[camera], first, end}; }
const SequenceVideoClip& frameClip(const SequenceVideoTrack& track, const EditSequenceDraft& s, qint64 frame)
{
    for (const auto& clip : track.clips) if (frame >= clip.startFrame && frame < clip.startFrame + sequenceVideoFrameCount(clip, s.frameRate)) return clip;
    throw std::runtime_error("missing output frame");
}
void selectionAndSources()
{
    const auto original = sample(); const auto made = apply(original, createRequest(original)); auto s = made.sequence;
    require(apply(original, createRequest(original)).sequence == s, "preview identity not deterministic");
    const auto group = s.multicamGroups[0]; const auto state = sequenceMulticamState(s, group);
    require(state.ready && state.sources.size() == 6 && state.output.size() == 1 && state.output[0].status == "aligned", state.message);
    require(state.firstFrame == 11 && state.endFrame == 154, "common range does not use shortest camera");
    require(s.videoTracks.size() == 6 && s.syncGroups == original.syncGroups, "creation changed synchronization baseline");
    QList<int> chosen(154, 0);
    const QList<QList<int>> changes{{2, 20, 41}, {4, 35, 67}, {1, 12, 27}, {3, 99, 154}, {0, 45, 51}};
    for (const auto& change : changes) {
        s = apply(s, selectRequest(s, change[0], change[1], change[2])).sequence;
        for (int frame = change[1]; frame < change[2]; ++frame) chosen[frame] = change[0];
        for (int frame = 11; frame < 154; ++frame) {
            const auto& expected = original.videoTracks[chosen[frame]].clips[0]; const auto& actual = frameClip(s.videoTracks.last(), s, frame);
            // 用原生帧率直接计算每一帧，检出反复覆盖导致的取样相位变化。
            const qint64 native = expected.sourceIn + (frame - expected.startFrame) * qint64(expected.sourceRate.numerator) * s.frameRate.denominator
                / (qint64(expected.sourceRate.denominator) * s.frameRate.numerator);
            require(actual.source == expected.source && actual.multicam == SequenceMulticamOrigin{group.id, expected.id}
                && sequenceVideoSourcePosition(actual, s.frameRate, frame - actual.startFrame) == native, "cut changed camera/source sampling phase");
        }
        for (int i = 0; i < 5; ++i) require(s.videoTracks[i] == original.videoTracks[i], "original camera was edited");
        require(s.audioTracks == original.audioTracks && s.syncGroups == original.syncGroups, "selection changed audio or baseline");
        for (const auto& item : sequenceMulticamState(s, group).output) require(item.status == "aligned", item.message);
    }
    const auto originalDigest = sequenceProductionTimelineDigest(s);
    const auto renamed = apply(s, {"rename", group.id, "新名称", {}, {}, {}, {}}).sequence;
    require(sequenceProductionTimelineDigest(renamed) == originalDigest, "metadata-only rename invalidated content digest");
    const auto removed = apply(s, {"remove", group.id, {}, {}, {}, {}, {}}).sequence;
    require(removed.multicamGroups.isEmpty() && removed.videoTracks.last().clips.size() == s.videoTracks.last().clips.size()
        && sequenceProductionTimelineDigest(removed) == originalDigest, "removing relationship removed content");
    for (const auto& clip : removed.videoTracks.last().clips) require(!clip.multicam, "origin survived removed group");
    std::cout << "PASS five mixed-rate cameras, exact repeated selection, original/audio preservation and metadata-only changes\n";
}
void failuresAndSynchronization()
{
    auto s = sample(); s = apply(s, createRequest(s)).sequence; const auto group = s.multicamGroups[0];
    QString error; SequenceMulticamPlan output; output.sequence = s; const auto preserved = s;
    const auto rejected = [&](const EditSequenceDraft& source, const SequenceMulticamRequest& request) {
        require(!planSequenceMulticam(source, request, &output, &error) && output.sequence == preserved && !error.isEmpty(), "failed plan changed output or omitted reason");
    };
    rejected(s, selectRequest(s, 2, 10, 40)); rejected(s, selectRequest(s, 2, 15, 155)); rejected(s, selectRequest(s, 2, 20, 20));
    auto missing = s; missing.videoTracks[0].clips.clear();
    require(validateEditSequence(missing, &error) && !sequenceMulticamState(missing, group).ready, "deleted camera identity not retained");
    rejected(missing, selectRequest(s, 1, 20, 40));
    auto locked = s; locked.lockedIds = {group.outputTrackId}; rejected(locked, selectRequest(s, 1, 20, 40));
    rejected(locked, {"remove", group.id, {}, {}, {}, {}, {}});
    auto changed = s; changed.videoTracks[0].clips[0].source.sha256 = QString(64, '9'); rejected(changed, selectRequest(s, 1, 20, 40));
    SequenceFineEditPlan slip;
    require(planSequenceFineEdit(s, {"slip", s.videoTracks[0].clips[0].id, {}, 1, {}}, &slip, &error), error);
    require(!sequenceMulticamState(slip.sequence, group).ready, "source drift marked usable");
    rejected(slip.sequence, selectRequest(s, 1, 20, 40));
    const auto out = s.videoTracks.last().clips[0].id;
    require(planSequenceFineEdit(s, {"slip", out, {}, 1, {}}, &slip, &error), error);
    auto state = sequenceMulticamState(slip.sequence, group);
    require(state.ready && state.output[0].status == "drifted", "output-only drift missed");
    SequenceCutPlan split;
    require(planSequenceCut(s, {"split", out, {}, 50}, &split, &error), error);
    require(split.sequence.videoTracks.last().clips[1].multicam == s.videoTracks.last().clips[0].multicam, "split lost origin");
    const auto right = split.sequence.videoTracks.last().clips[1].id;
    auto different = split.sequence; different.videoTracks.last().clips[1].multicam->cameraId = group.cameraIds[1];
    require(!planSequenceCut(different, {"merge", out, right, 0}, &split, &error), "merge discarded different origin");
    auto invalid = s; invalid.multicamGroups[0].cameraIds[1] = group.cameraIds[0]; require(!validateEditSequence(invalid, &error), "duplicate camera accepted");
    invalid = s; invalid.multicamGroups[0].cameraIds[0] = out; require(!validateEditSequence(invalid, &error), "nested output camera accepted");
    invalid = s; invalid.multicamGroups[0].audioId = s.videoTracks[0].id; require(!validateEditSequence(invalid, &error), "wrong reference type accepted");
    // 最后合法帧边界不能因 frameAtSample 的半开区间约定被拒绝。
    auto day = sample(); const media::FrameTime clock(day.frameRate); auto& audio = day.audioTracks[0].clips[0];
    audio.sourceSampleRate = 48000; audio.sourceSampleCount = clock.sampleAt(clock.maximumFrame(), 48000);
    audio.sourceIn = 0; audio.startSample = 0; audio.sourceOut = audio.sourceSampleCount;
    SequenceSyncPlan sync; const auto initial = createRequest(day);
    require(planSequenceSynchronization(day, {"rebase", day.syncGroups[0].id, "全天", audio.id, initial.cameraIds + QStringList{audio.id}}, &sync, &error), error);
    const auto full = apply(sync.sequence, createRequest(sync.sequence)).sequence;
    require(sequenceMulticamState(full, full.multicamGroups[0]).ready, "last legal sample boundary rejected");
    std::cout << "PASS atomic invalid range/locks, missing and changed sources, output drift, split/merge and 24-hour boundary\n";
}
void codecAndCopies()
{
    auto s = sample(); s = apply(s, createRequest(s)).sequence; QByteArray bytes; QString error; EditSequenceDraft decoded;
    require(encodeEditSequence(s, &bytes, &error) && decodeEditSequence(bytes, &decoded, &error) && decoded == s, error);
    const auto json = QJsonDocument::fromJson(bytes).object(); require(json["formatVersion"] == 16, "wrong format");
    auto wrong = json; wrong["formatVersion"] = 15;
    require(!decodeEditSequence(QJsonDocument(wrong).toJson(), &decoded, &error) && decoded == s, "legacy accepted future fields");
    wrong = json; auto groups = wrong["multicamGroups"].toArray(); auto group = groups[0].toObject(); group["cameraIds"] = 5; groups[0] = group; wrong["multicamGroups"] = groups;
    require(!decodeEditSequence(QJsonDocument(wrong).toJson(), &decoded, &error) && decoded == s, "wrong type accepted");
    require(forkEditSequenceVersion(s, "独立副本", &decoded, &error) && decoded.multicamGroups == s.multicamGroups, error);
    ProjectDraft draft; draft.editSequences = {s}; const auto targetEpisode = id();
    copyEpisodeEditSequences(&draft, s.episodeId, targetEpisode, {}, {}, {}, {});
    const auto copied = draft.editSequences.last(); const auto copiedGroup = copied.multicamGroups[0];
    require(copiedGroup.id != s.multicamGroups[0].id && copiedGroup.audioId != s.multicamGroups[0].audioId
        && copiedGroup.outputTrackId != s.multicamGroups[0].outputTrackId && sequenceMulticamState(copied, copiedGroup).ready, "episode copy retained stale IDs");
    for (const auto& item : sequenceMulticamState(copied, copiedGroup).output) require(item.status == "aligned", item.message);
    auto all = sequenceContentIds(s); s.groups = {{id(), id(), "完整多机位", "custom", {}, all.values()}};
    auto target = sample(); QStringList notices;
    require(reuseSequenceGroup(s, s.groups[0].id, target, 1200, &decoded, &notices, &error), error);
    require(decoded.multicamGroups.size() == 1 && decoded.multicamGroups[0].id != s.multicamGroups[0].id, "complete reuse lost identity mapping");
    // 非整数帧对应采样的共同移动可能有不足一采样的真实残差，不能伪报完全同步。
    const auto reusedState = sequenceMulticamState(decoded, decoded.multicamGroups[0]);
    require(reusedState.sources.size() == 6 && reusedState.output.size() == 1, "complete reuse lost sources/output");
    s.groups[0].memberIds = {s.videoTracks.last().clips[0].id};
    require(reuseSequenceGroup(s, s.groups[0].id, target, 1200, &decoded, &notices, &error), error);
    require(decoded.multicamGroups.isEmpty() && !decoded.videoTracks.last().clips[0].multicam, "partial reuse carried broken relationship");
    std::cout << "PASS strict format16, independent version, episode remap and full/partial reuse\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    try { selectionAndSources(); failuresAndSynchronization(); codecAndCopies(); return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
