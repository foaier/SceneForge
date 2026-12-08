#include "../src/project/sequenceorigins.h"
#include "../src/project/projectcontroller.h"
#include "../src/project/sequencesubtitles.h"
#include <QCoreApplication>
#include <QJsonDocument>
#include <QSettings>
#include <QTemporaryDir>
#include <QUuid>
#include <iostream>
#include <source_location>
#include <stdexcept>

using namespace sceneforge::project;
namespace {
void require(bool ok, const QString& message, std::source_location at = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(at.line()) + ": " + message).toStdString()); }
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
QVariantMap entry(const QVariantMap& report, const QString& kind, const QString& identity)
{
    require(report.value("ready").toBool(), report.value("error").toString());
    for (const auto& value : report.value("entries").toList()) {
        const auto item = value.toMap();
        if (item.value("kind") == kind && item.value("id") == identity) return item;
    }
    throw std::runtime_error(("missing origin " + kind + " " + identity).toStdString());
}
struct Fixture {
    ProjectDraft draft; EditSequenceDraft sequence; QString shotId = id(), sceneId = id(), blockId = id(), characterId = id();
    QString assetId = id(), lineId = id(), candidateId = id(), clipId = id(), videoId = id(), cueId = id(), subtitleId = id();
    Fixture() {
        EpisodeDraft episode; episode.id = id(); episode.title = "第一集";
        SceneDraft scene; scene.id = sceneId; scene.title = "同名场次"; scene.bibleItemIds = {characterId}; episode.scenes = {scene};
        ScriptBlockDraft block; block.id = blockId; block.sceneId = sceneId; block.blockType = "dialogue"; block.text = "原台词 <原文>";
        episode.scriptBlocks = {block};
        ShotDraft shot; shot.id = shotId; shot.sceneId = sceneId; shot.title = "同名镜头";
        shot.scriptBlockIds = {blockId}; shot.bibleItemIds = {characterId}; shot.mediaAssets = {{assetId, "video_candidate", 0}}; episode.shots = {shot};
        draft.episodes = {episode};
        BibleItemDraft character; character.id = characterId; character.itemType = "character"; character.name = "同名角色"; draft.bibleItems = {character};
        MediaAssetDraft asset; asset.id = assetId; asset.mediaType = "audio"; asset.sha256 = QString(64, 'a');
        asset.sourceName = "同名素材.wav"; asset.relativePath = "media/source.wav"; draft.mediaAssets = {asset};
        DialogueLineDraft line; line.id = lineId; line.episodeId = episode.id; line.sourceBlockId = blockId;
        line.sourceText = block.text; line.sourceLanguage = "中文"; line.sourceBlockType = "dialogue";
        line.sceneId = sceneId; line.language = "中文"; line.text = block.text; line.characterId = characterId; line.speakerKind = "character";
        DialogueAudioDraft audio; audio.id = candidateId; audio.assetId = assetId; audio.title = "采用录音"; audio.status = "accepted";
        audio.shotId = shotId; audio.endFrame = 48000; audio.format.sampleRate = 48000; audio.inputSnapshot = dialogueAudioInput(draft, line);
        line.audioCandidates = {audio}; draft.dialogueLines = {line};
        sequence.sequenceId = id(); sequence.versionId = id(); sequence.revisionId = id(); sequence.episodeId = episode.id;
        sequence.name = "剪辑版本"; sequence.language = "中文";
        SequenceAudioClip clip; clip.id = clipId; clip.dialogueId = lineId; clip.candidateId = candidateId;
        clip.source = {assetId, asset.sha256, id(), 0}; clip.sourceSampleCount = 48000; clip.sourceOut = 48000;
        sequence.audioTracks = {{id(), "声音", false, {clip}}};
        SequenceVideoClip video; video.id = videoId; video.shotId = shotId; video.source = clip.source; video.sourceFrameCount = 25; video.sourceOut = 25;
        sequence.videoTracks = {{id(), "画面", true, {video}}};
        SoundCueDraft cue; cue.id = cueId; cue.episodeId = episode.id; cue.sceneId = sceneId; cue.shotId = shotId;
        cue.title = "背景音乐"; SoundCandidateDraft sound; static_cast<AudioClipDraft&>(sound) = audio; sound.id = id();
        sound.directionSnapshot = soundDirectionSnapshot(cue); cue.candidates = {sound}; draft.soundCues = {cue};
        SubtitleTrackDraft track; track.id = subtitleId; track.episodeId = episode.id; track.language = "中文"; track.revisionId = id(); track.shotId = shotId;
        SubtitleSegmentDraft segment; segment.id = id(); segment.revisionId = id(); segment.text = "字幕原文"; segment.endMilliseconds = 1000;
        track.segments = {segment}; draft.subtitleTracks = {track};
        sequence.subtitleBindings = {{id(), track.id, track.revisionId, sequenceTimelineDigest(sequence), 0, 1000, 0}};
    }
    QVariantMap report(const QString& clip = {}) { return sequenceContentOrigins(draft, sequence, clip.isEmpty() ? clipId : clip); }
};
void chainsAndReadOnly()
{
    Fixture f; const auto original = f.sequence; const auto r = f.report();
    for (const auto& pair : QList<QPair<QString, QString>>{{"asset", f.assetId}, {"dialogue", f.lineId}, {"dialogueCandidate", f.candidateId},
            {"shot", f.shotId}, {"scene", f.sceneId}, {"script", f.blockId}, {"bible", f.characterId}})
        require(entry(r, pair.first, pair.second)["available"].toBool(), "missing complete audio lineage");
    require(r["entries"].toList().size() == 7 && f.sequence == original, "duplicate relationships or read modified sequence");
    require(entry(r, "asset", f.assetId)["text"].toString().contains("未检查文件"), "registration described as file verification");
    const auto video = f.report(f.videoId); require(entry(video, "asset", f.assetId)["warning"].toString().contains("类型"), "wrong type not warned");
    auto& clip = f.sequence.audioTracks[0].clips[0]; clip.dialogueId.clear(); clip.soundCueId = f.cueId; clip.candidateId = f.draft.soundCues[0].candidates[0].id;
    const auto sounds = f.report(); require(entry(sounds, "sound", f.cueId)["available"].toBool()
        && entry(sounds, "soundCandidate", clip.candidateId)["available"].toBool(), "sound chain missing");
    clip.soundCueId.clear(); clip.candidateId.clear(); require(f.report()["entries"].toList().size() == 1, "independent asset inferred unrelated origin");
    const auto subtitles = f.report(f.sequence.subtitleBindings[0].id);
    require(entry(subtitles, "subtitle", f.subtitleId)["text"].toString().contains("字幕原文"), "subtitle range not located");
    f.draft.subtitleTracks[0].revisionId = id();
    require(!entry(f.report(f.sequence.subtitleBindings[0].id), "subtitle", f.subtitleId)["warning"].toString().isEmpty(), "stale subtitle revision hidden");
    require(!f.report(id())["ready"].toBool(), "unknown clip accepted");
    std::cout << "PASS video/audio/narrative/sound/subtitle origin chains, deduplication, explicit file unknown and readonly content\n";
}
void scopedMissingAndChanged()
{
    Fixture f; auto& episode = f.draft.episodes[0];
    auto decoy = episode.shots[0]; decoy.id = id(); episode.shots.append(decoy);
    episode.shots.removeFirst(); require(!entry(f.report(), "shot", f.shotId)["available"].toBool(), "same-title shot substituted");
    auto missing = f.draft.dialogueLines[0].audioCandidates[0]; f.draft.dialogueLines[0].audioCandidates.clear();
    require(!entry(f.report(), "dialogueCandidate", f.candidateId)["available"].toBool(), "missing audio candidate substituted");
    f.draft.dialogueLines[0].audioCandidates = {missing};
    episode.scriptBlocks[0].text = "改动后的台词";
    require(entry(f.report(), "script", f.blockId)["warning"].toString().contains("不同")
        && entry(f.report(), "script", f.blockId)["text"].toString().contains("原台词 <原文>"), "script change or recorded text lost");
    auto& line = f.draft.dialogueLines[0];
    ScriptVersionDraft first; first.id = id(); first.language = "English"; first.blocks = episode.scriptBlocks; first.blocks[0].text = "First version";
    auto second = first; second.id = id(); second.blocks[0].text = "Second version";
    episode.scriptVersions = {first, second}; line.sourceVersionId = second.id;
    auto source = entry(f.report(), "script", f.blockId);
    require(source["text"].toString().contains("Second version") && source["versionId"] == second.id, "same block ID from wrong script version");
    episode.scriptVersions.removeLast(); require(!entry(f.report(), "script", f.blockId)["available"].toBool(), "missing version fell back to original script");
    f.draft.mediaAssets[0].sha256 = QString(64, 'b'); require(!entry(f.report(), "asset", f.assetId)["warning"].toString().isEmpty(), "asset identity change hidden");
    f.draft.mediaAssets.clear(); require(!entry(f.report(), "asset", f.assetId)["available"].toBool(), "missing asset accepted");
    Fixture moved; EpisodeDraft destination; destination.id = id(); destination.title = "第二集";
    destination.shots = moved.draft.episodes[0].shots; moved.draft.episodes[0].shots.clear(); moved.draft.episodes.append(destination);
    const auto shot = entry(moved.report(), "shot", moved.shotId);
    require(shot["available"].toBool() && shot["episodeId"] == destination.id && shot["warning"].toString().contains("其他分集"), "moved stable shot not located");
    std::cout << "PASS same-title isolation, same block ID in different versions, missing/version/deleted origins, changed text/asset and cross-episode location\n";
}
void controllerSnapshotChecks()
{
    QTemporaryDir root; ProjectRepository repository; ProjectInfo info; ProjectDraft draft; QString error;
    require(repository.setLibraryRoot(root.path(), &error) && repository.createProject("Origins", {}, "series", &info, &error)
        && repository.loadDraft(&draft, &error), error);
    SceneDraft scene; scene.id = id(); scene.title = "场次"; draft.episodes[0].scenes = {scene};
    ShotDraft shot; shot.id = id(); shot.title = "镜头"; shot.sceneId = scene.id; draft.episodes[0].shots = {shot};
    EditSequenceDraft sequence; sequence.sequenceId = id(); sequence.versionId = id(); sequence.revisionId = id();
    sequence.episodeId = draft.episodes[0].id; sequence.name = "剪辑"; sequence.language = "中文";
    SequenceVideoClip clip; clip.id = id(); clip.shotId = shot.id; clip.source = {id(), QString(64, 'a'), id(), 0}; clip.sourceFrameCount = 25; clip.sourceOut = 25;
    sequence.videoTracks = {{id(), "画面", true, {clip}}}; draft.editSequences = {sequence};
    require(repository.saveDraft(draft, &error), error); repository.closeProject(); ProjectController c;
    require(c.setLibraryRoot(root.path()) && c.openProject(info.path), c.errorMessage());
    const auto baseline = c.editSequenceSnapshot(sequence.versionId); const auto history = c.editSequenceHistory(baseline);
    const auto origin = entry(c.editSequenceOrigins(baseline, clip.id), "shot", shot.id);
    require(c.resolveEditSequenceOrigin(baseline, clip.id, origin["key"].toString())["ready"].toBool()
        && !c.resolveEditSequenceOrigin(baseline, clip.id, "shot/forged")["ready"].toBool(), "origin resolution not restricted to current chain");
    require(c.editSequenceSnapshot(sequence.versionId) == baseline && c.editSequenceHistory(baseline) == history, "lookup changed history/context");
    require(c.renameEditSequence(baseline, "改名") && !c.resolveEditSequenceOrigin(baseline, clip.id, origin["key"].toString())["ready"].toBool(), "stale source jump accepted");
    const auto saved = c.editSequenceSnapshot(sequence.versionId);
    require(c.closeProject() && c.openProject(info.path) && !c.editSequenceOrigins(saved, clip.id)["ready"].toBool(), "prior-session source snapshot accepted");
    require(c.editSequenceOrigins(c.editSequenceSnapshot(sequence.versionId), clip.id)["ready"].toBool(), "reopen lost source navigation");
    require(c.createEpisode("Other") && !c.editSequenceOrigins(c.editSequenceSnapshot(sequence.versionId), clip.id)["ready"].toBool(), "wrong episode accepted");
    std::cout << "PASS current-snapshot origin resolution, forged target refusal, read-only history, stale edits and reopened-session isolation\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir config;
    QCoreApplication::setOrganizationName("SceneForgeOriginTests"); QCoreApplication::setApplicationName("Origins");
    QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, config.path());
    try { chainsAndReadOnly(); scopedMissingAndChanged(); controllerSnapshotChecks(); }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
    return 0;
}
