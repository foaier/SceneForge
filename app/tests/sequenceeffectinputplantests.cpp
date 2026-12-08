#include "../src/project/sequenceeffectinputplan.h"
#include "../src/project/sequencevideoretimeplan.h"
#include "../src/project/sequencecut.h"
#include <QCoreApplication>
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
void run()
{
    EditSequenceDraft s; s.sequenceId = id(); s.versionId = id(); s.revisionId = id(); s.episodeId = id();
    s.name = "未保存的效果输入参照"; s.language = "中文"; s.frameRate = {50, 1}; s.width = 320; s.height = 180;
    SequenceVideoClip clip; clip.id = id(); clip.source = {id(), QString(64, 'a'), id(), 2}; clip.sourceRate = {24000, 1001};
    clip.sourceFrameCount = 200; clip.sourceIn = 30; clip.sourceOut = 150; clip.startFrame = 10;
    const auto transform = defaultSequenceVideoEffect("transform", 200, id());
    const auto mask = defaultSequenceVideoEffect("mask", 200, id());
    const auto grade = defaultSequenceVideoEffect("colorGrade", 200, id());
    clip.effects = {transform, mask, grade}; s.videoTracks = {{id(), "画面", true, {clip}}};
    SequenceAudioClip audio; audio.id = id(); audio.source = {id(), QString(64, 'b'), id(), 0};
    audio.sourceSampleCount = audio.sourceOut = 480000; s.audioTracks = {{id(), "原声音", false, {audio}}};
    SequenceVideoRetimePlan retimed; QString error;
    require(planSequenceVideoRetime(s, {clip.id, 30, 150, {3, 2}, true}, &retimed, &error), error);
    SequenceCutPlan split;
    require(planSequenceCut(retimed.sequence, {"split", clip.id, {}, 40}, &split, &error), error);
    s = split.sequence; const auto selectedId = s.videoTracks[0].clips[1].id;
    s.videoTracks[0].visible = false; s.lockedIds = {selectedId}; const auto saved = s;
    auto pending = clip.effects; pending[0].parameters["x"].value = .2; pending[2].parameters["exposure"].value = 1;
    for (qint64 frame : {0, 31, 70, 149, 199}) {
        EditSequenceDraft result;
        require(makeSequenceEffectInputFrame(s, selectedId, mask.id, pending, frame, &result, &error), error);
        require(result.videoTracks.size() == 1 && result.videoTracks[0].visible && result.audioTracks.isEmpty()
            && result.subtitleBindings.isEmpty() && result.graphicTracks.isEmpty() && result.videoTransitions.isEmpty()
            && result.multicamGroups.isEmpty() && result.syncGroups.isEmpty() && result.lockedIds.isEmpty(), "reference retained unrelated timeline content");
        const auto& one = result.videoTracks[0].clips[0];
        require(one.source == clip.source && one.sourceRate == clip.sourceRate && one.sourceFrameCount == 200
            && one.id == selectedId && result.frameRate == clip.sourceRate && result.width == 320 && result.height == 180,
            "reference lost source identity, native rate or canvas");
        require(one.effects == QList<SequenceVideoEffect>{pending[0]} && !one.retime && !one.timing && !one.window
            && !one.multicam && one.startFrame == 0 && one.sourceIn == frame && one.sourceOut == frame + 1
            && sequenceVideoFrameCount(one, result.frameRate) == 1 && sequenceVideoSourcePosition(one, result.frameRate, 0) == frame,
            "reference sampled timeline/retimed frame or applied selected/later effects");
        require(s == saved, "reference changed saved sequence");
    }
    EditSequenceDraft unchanged = saved;
    for (qint64 frame : {-1, 200}) require(!makeSequenceEffectInputFrame(s, selectedId, mask.id, pending, frame, &unchanged, &error) && unchanged == saved, "range failure changed output");
    pending[1].firstFrame = 30; pending[1].endFrame = 100;
    require(!makeSequenceEffectInputFrame(s, selectedId, mask.id, pending, 20, &unchanged, &error), "reference ignored effect range");
    require(!makeSequenceEffectInputFrame(s, id(), mask.id, pending, 40, &unchanged, &error)
        && !makeSequenceEffectInputFrame(s, selectedId, id(), pending, 40, &unchanged, &error), "missing target accepted");
    pending[2].parameters["exposure"].value = 9;
    require(!makeSequenceEffectInputFrame(s, selectedId, mask.id, pending, 40, &unchanged, &error) && unchanged == saved, "invalid pending effect accepted");
    std::cout << "PASS readonly native input plan after reverse/split, exact single frame, preceding pending effects, source identity and atomic rejection\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    try { run(); return 0; } catch (const std::exception& failure) { std::cerr << failure.what() << '\n'; return 1; }
}
