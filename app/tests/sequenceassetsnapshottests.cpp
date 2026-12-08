#include "../src/media/sequenceassetsnapshot.h"
#include "../src/project/shotmediaasset.h"
#include "../src/project/sequencesubtitles.h"
#include "wavefixture.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QUuid>
#include <iostream>
#include <source_location>
#include <stdexcept>

using namespace sceneforge;
using namespace sceneforge::project;
namespace {
void require(bool ok, const QString& message, std::source_location location = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(location.line()) + ": " + message).toStdString()); }
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
QByteArray bytes(const QString& path)
{ QFile f(path); require(f.open(QIODevice::ReadOnly), f.errorString()); return f.readAll(); }
void write(const QString& path, const QByteArray& value)
{ QFile f(path); require(f.open(QIODevice::WriteOnly) && f.write(value) == value.size(), f.errorString()); }
struct Fixture {
    QTemporaryDir root;
    ProjectInfo project;
    ProjectDraft draft;
    MediaAssetDraft asset;
    QString version, lineId, candidateId, error;
    Fixture()
    {
        project.id = id(); project.path = root.path();
        const auto path = root.filePath("source.wav"); require(writeSilentWave(path), "write WAV");
        require(storeShotMediaAsset(root.path(), path, "audio", &asset, &error), error);
        asset.rightsStatus = "authorized"; draft.mediaAssets.append(asset);
        EpisodeDraft episode; episode.id = id(); draft.episodes.append(episode);
        DialogueLineDraft line; line.id = id(); lineId = line.id; line.episodeId = episode.id;
        line.text = QStringLiteral("原始对白"); line.language = QStringLiteral("中文"); line.speakerKind = "narration";
        DialogueAudioDraft audio; audio.id = id(); candidateId = audio.id; audio.assetId = asset.id;
        audio.title = "Original recording"; audio.status = "accepted"; audio.rightsStatus = "authorized";
        require(media::probeWaveAudio(QDir(root.path()).filePath(asset.relativePath), &audio.format, &error), error);
        audio.firstFrame = 17; audio.endFrame = audio.format.frameCount - 29;
        audio.inputSnapshot = dialogueAudioInput(draft, line); line.audioCandidates.append(audio); draft.dialogueLines.append(line);
        EditSequenceDraft sequence; sequence.sequenceId = id(); sequence.versionId = id(); version = sequence.versionId;
        sequence.revisionId = id(); sequence.episodeId = episode.id; sequence.name = "Actual sequence";
        sequence.language = line.language; sequence.frameRate = {30000, 1001};
        SequenceAudioClip clip; clip.id = id(); clip.dialogueId = line.id; clip.candidateId = audio.id;
        clip.source = {asset.id, asset.sha256, id(), 0}; clip.sourceSampleRate = audio.format.sampleRate;
        clip.sourceSampleCount = audio.format.frameCount; clip.sourceIn = audio.firstFrame; clip.sourceOut = audio.endFrame;
        sequence.audioTracks.append({id(), "Voice", false, {clip}}); draft.editSequences.append(sequence);
    }
};
bool issue(const SequenceInputPlan& plan, const QString& code)
{ for (const auto& i : plan.issues) if (i.code == code) return true; return false; }
void references()
{
    Fixture f; SequenceInputPlan baseline; QString error;
    require(collectSequenceInputs(f.draft, f.version, &baseline, &error) && baseline.issues.isEmpty(), error);
    auto changed = f.draft; changed.dialogueLines[0].text = "Changed narration"; SequenceInputPlan plan;
    require(collectSequenceInputs(changed, f.version, &plan, &error) && issue(plan, "dialogue_changed")
        && plan.contextDigest != baseline.contextDigest && plan.sequence == baseline.sequence, "dialogue change silently replaced edit");
    changed = f.draft; auto newTake = changed.dialogueLines[0].audioCandidates[0]; newTake.id = id();
    changed.dialogueLines[0].audioCandidates[0].status = "candidate"; changed.dialogueLines[0].audioCandidates.append(newTake);
    require(collectSequenceInputs(changed, f.version, &plan, &error) && issue(plan, "candidate_not_adopted")
        && plan.sequence.audioTracks[0].clips[0].candidateId == f.candidateId, "newly adopted recording rebound old edit");
    changed.dialogueLines.clear();
    require(collectSequenceInputs(changed, f.version, &plan, &error) && issue(plan, "dialogue_missing")
        && issue(plan, "candidate_missing") && plan.assets.size() == 1, "lost original when dialogue removed");
    changed = f.draft; changed.dialogueLines[0].episodeId = id();
    require(collectSequenceInputs(changed, f.version, &plan, &error) && issue(plan, "dialogue_missing"), "moved dialogue remained current");
    changed = f.draft; changed.dialogueLines[0].language = "English";
    require(collectSequenceInputs(changed, f.version, &plan, &error) && issue(plan, "language_changed"), "cross-language source not detected");
    changed = f.draft; changed.dialogueLines[0].speakerKind = "character"; changed.dialogueLines[0].characterId = id();
    require(collectSequenceInputs(changed, f.version, &plan, &error) && issue(plan, "speaker_unknown"), "missing character hidden");
    changed = f.draft; changed.dialogueLines[0].originalLineId = id();
    require(collectSequenceInputs(changed, f.version, &plan, &error) && issue(plan, "script_changed"), "missing translated source hidden");
    changed = f.draft; changed.mediaAssets[0].sha256 = QString(64, '0'); plan = baseline;
    require(!collectSequenceInputs(changed, f.version, &plan, &error) && plan.contextDigest == baseline.contextDigest, "changed registration accepted/mutated plan");
    changed = f.draft; changed.mediaAssets.append(changed.mediaAssets[0]);
    require(!collectSequenceInputs(changed, f.version, &plan, &error), "duplicate asset accepted");
    changed = f.draft; changed.dialogueLines[0].audioCandidates[0].assetId = id();
    require(!collectSequenceInputs(changed, f.version, &plan, &error), "candidate changed asset silently");
    changed = f.draft; changed.dialogueLines[0].audioCandidates[0].format.frameCount++;
    require(!collectSequenceInputs(changed, f.version, &plan, &error), "source sample count mismatch accepted");
    changed = f.draft;
    VoiceAuthorizationDraft authorization; authorization.id = id(); authorization.terms = defaultVoiceAuthorizationTerms();
    for (const auto* key : {"name", "owner", "source", "evidence", "usageScope"}) authorization.terms[key] = "Fixture declaration";
    authorization.terms["relationship"] = "self"; authorization.terms["noExpiry"] = true;
    authorization.terms["purposes"] = QVariantList{QString("narration")};
    authorization.confirmedDigest = voiceAuthorizationDigest(authorization.terms);
    authorization.confirmedAt = QDateTime::currentDateTimeUtc().addSecs(-60).toString(Qt::ISODateWithMs);
    authorization.assetLinks.append(QVariantMap{{"assetId", f.asset.id}, {"scopeDigest", authorization.confirmedDigest}, {"linkedAt", authorization.confirmedAt}});
    changed.voiceAuthorizations.append(authorization);
    require(collectSequenceInputs(changed, f.version, &plan, &error) && !issue(plan, "voice_authorization"), "authorized narration treated as dialogue");
    const auto authorizedDigest = plan.contextDigest;
    changed.voiceAuthorizations[0].revokedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    changed.voiceAuthorizations[0].revocationReason = "Test revocation";
    require(collectSequenceInputs(changed, f.version, &plan, &error) && issue(plan, "voice_authorization")
        && plan.contextDigest != authorizedDigest, "authorization revocation did not invalidate context");
    std::cout << "PASS source identity, changed/adopted/missing/moved dialogue, language and actual sample registration\n";
}
void snapshots()
{
    Fixture f; QString error; std::atomic_bool cancelled{false};
    const auto original = QDir(f.root.path()).filePath(f.asset.relativePath);
    const auto input = bytes(original);
    QString privateCopy;
    {
        media::SequenceAssetSnapshot snapshot;
        require(snapshot.prepare(f.project, f.draft, f.version, cancelled, &error), error);
        privateCopy = snapshot.assetPath(f.asset.id);
        require(snapshot.isPrepared() && privateCopy != original && bytes(privateCopy) == input
            && snapshot.matchesContext(f.project, f.draft) && snapshot.verifyOriginals(cancelled, &error), "snapshot incomplete");
        require(!snapshot.prepare(f.project, f.draft, f.version, cancelled, &error)
            && snapshot.isPrepared() && bytes(privateCopy) == input, "reused snapshot changed session");
        auto otherProject = f.project; otherProject.id = id();
        require(!snapshot.matchesContext(otherProject, f.draft), "same-path replacement project reused old snapshot");
        auto changed = f.draft; changed.dialogueLines[0].text += " revision";
        require(!snapshot.matchesContext(f.project, changed), "stale dialogue context accepted");
        changed = f.draft; changed.editSequences[0].audioTracks[0].clips[0].startSample++;
        require(!snapshot.matchesContext(f.project, changed), "changed sequence without revision accepted");
        changed = f.draft; SubtitleTrackDraft subtitle; subtitle.id = id(); subtitle.episodeId = changed.episodes[0].id;
        subtitle.language = "English"; subtitle.revisionId = id(); changed.subtitleTracks.append(subtitle);
        require(snapshot.matchesContext(f.project, changed), "other-language subtitle invalidated Chinese context");
        changed.subtitleTracks[0].language = QStringLiteral("中文");
        require(!snapshot.matchesContext(f.project, changed), "same-language subtitle change not detected");
        auto tampered = input; tampered[tampered.size() - 1] = '\1'; write(original, tampered);
        require(!snapshot.verifyOriginals(cancelled, &error) && bytes(privateCopy) == input, "same-size source tampering contaminated snapshot");
        media::SequenceAssetSnapshot failed;
        require(!failed.prepare(f.project, f.draft, f.version, cancelled, &error) && !failed.isPrepared()
            && failed.assetPath(f.asset.id).isEmpty(), "tampered source published partial snapshot");
        write(original, input);
        require(snapshot.verifyOriginals(cancelled, &error) && failed.prepare(f.project, f.draft, f.version, cancelled, &error), error);
        require(QFile::rename(original, original + ".missing"), "hide source");
        require(!snapshot.verifyOriginals(cancelled, &error) && bytes(privateCopy) == input, "missing source not detected");
        require(QFile::rename(original + ".missing", original), "restore source");
    }
    require(!QFile::exists(privateCopy) && bytes(original) == input, "snapshot cleanup changed original or leaked temp copy");
    media::SequenceAssetSnapshot limited; media::SequenceSnapshotLimits limits;
    limits.maximumTotalBytes = f.asset.fileSize - 1;
    require(!limited.prepare(f.project, f.draft, f.version, cancelled, &error, limits) && !limited.isPrepared(), "ignored byte budget");
    cancelled = true;
    require(!limited.prepare(f.project, f.draft, f.version, cancelled, &error) && !limited.isPrepared(), "ignored cancellation");
    cancelled = false;
    // 两个片段使用同一原件，只封存一次，空间预算按唯一资产计算。
    auto clip = f.draft.editSequences[0].audioTracks[0].clips[0]; clip.id = id(); clip.startSample = 48000;
    f.draft.editSequences[0].audioTracks[0].clips.append(clip); limits.maximumTotalBytes = f.asset.fileSize;
    require(limited.prepare(f.project, f.draft, f.version, cancelled, &error, limits)
        && limited.plan().assets.size() == 1, error);
    auto missing = f.asset; missing.id = id(); missing.relativePath = "media/originals/shot-assets/" + missing.id + ".wav";
    f.draft.mediaAssets.append(missing);
    auto& lastClip = f.draft.editSequences[0].audioTracks[0].clips.last();
    lastClip.dialogueId.clear(); lastClip.candidateId.clear(); lastClip.source.assetId = missing.id;
    media::SequenceAssetSnapshot partial;
    require(!partial.prepare(f.project, f.draft, f.version, cancelled, &error) && !partial.isPrepared()
        && partial.assetPath(f.asset.id).isEmpty(), "second source failure published first asset");
    std::cout << "PASS actual WAV immutable copy, duplicate source budget, stale contexts, cancellation, tampering, missing source, retry and cleanup\n";
}
void soundAndVideoReferences()
{
    Fixture f; SequenceInputPlan plan; QString error;
    auto& clip = f.draft.editSequences[0].audioTracks[0].clips[0];
    SoundCueDraft cue; cue.id = id(); cue.episodeId = f.draft.episodes[0].id; cue.language = QStringLiteral("中文");
    cue.category = "music"; cue.title = "Background";
    SoundCandidateDraft candidate; static_cast<AudioClipDraft&>(candidate) = f.draft.dialogueLines[0].audioCandidates[0];
    candidate.directionSnapshot = soundDirectionSnapshot(cue); cue.candidates.append(candidate); f.draft.soundCues.append(cue);
    clip.dialogueId.clear(); clip.soundCueId = cue.id;
    require(collectSequenceInputs(f.draft, f.version, &plan, &error) && plan.issues.isEmpty(), error);
    require(plan.duckedClipIds == QSet<QString>{clip.id}, "sound ducking was not captured");
    const auto duckedContext = plan.contextDigest; f.draft.soundCues[0].duckForDialogue = false;
    require(collectSequenceInputs(f.draft, f.version, &plan, &error) && plan.duckedClipIds.isEmpty()
        && plan.contextDigest != duckedContext, "disabling ducking retained old rendering context");
    f.draft.soundCues[0].duckForDialogue = true;
    f.draft.soundCues[0].directions["mood"] = "calm";
    require(collectSequenceInputs(f.draft, f.version, &plan, &error) && issue(plan, "sound_changed"), "new sound direction not detected");
    // 此段仅核对登记关系，不声称虚构视频已解码或可以播放。
    auto video = f.asset; video.id = id(); video.mediaType = "video"; video.format = "mp4";
    video.relativePath = "media/originals/shot-assets/" + video.id + ".mp4"; f.draft.mediaAssets.append(video);
    ShotDraft shot; shot.id = id(); shot.sceneId = id(); shot.mediaAssets.append({video.id, "picture", 0});
    f.draft.episodes[0].shots.append(shot);
    auto& sequence = f.draft.editSequences[0];
    sequence.videoTracks.append({id(), "Picture", true,
        {{id(), shot.id, {video.id, video.sha256, id(), 0}, sequence.frameRate, 100, 1, 50, 0}}});
    require(collectSequenceInputs(f.draft, f.version, &plan, &error) && !issue(plan, "shot_media_changed"), error);
    auto cross = f.draft; EpisodeDraft target; target.id = id(); cross.episodes.append(target);
    cross.editSequences[0].episodeId = target.id; cross.editSequences[0].language = "English";
    require(collectSequenceInputs(cross, f.version, &plan, &error) && issue(plan, "shot_other_episode")
        && issue(plan, "sound_other_episode") && issue(plan, "language_changed") && !issue(plan, "candidate_missing")
        && plan.duckedClipIds.contains(clip.id), "cross-episode sound/video lost source or ducking");
    cross.soundCues[0].candidates[0].assetId = id();
    require(!collectSequenceInputs(cross, f.version, &plan, &error), "cross-episode candidate mismatch bypassed source check");
    f.draft.episodes[0].shots[0].mediaAssets.clear();
    require(collectSequenceInputs(f.draft, f.version, &plan, &error) && issue(plan, "shot_media_changed"), "removed video relation not detected");
    f.draft.episodes[0].shots.clear();
    require(collectSequenceInputs(f.draft, f.version, &plan, &error) && issue(plan, "shot_missing"), "split/deleted shot not detected");
    std::cout << "PASS sound direction and shot/media relation changes remain explicit without rebinding\n";
}
void crossEpisodeSources()
{
    Fixture f; EpisodeDraft target; target.id = id(); target.title = "第二集"; f.draft.episodes.append(target);
    auto& sequence = f.draft.editSequences[0]; const auto origin = sequence.episodeId;
    sequence.episodeId = target.id; sequence.language = "English";
    SequenceInputPlan plan; QString error;
    require(collectSequenceInputs(f.draft, f.version, &plan, &error) && issue(plan, "dialogue_other_episode")
        && issue(plan, "language_changed") && !issue(plan, "candidate_missing"), "known cross-episode dialogue treated as missing");
    const auto before = plan.contextDigest; f.draft.dialogueLines[0].text = "原集修改了对白";
    require(collectSequenceInputs(f.draft, f.version, &plan, &error) && issue(plan, "dialogue_changed")
        && plan.contextDigest != before, "foreign dialogue change retained old context");
    const auto asset = f.draft.dialogueLines[0].audioCandidates[0].assetId;
    f.draft.dialogueLines[0].audioCandidates[0].assetId = id();
    require(!collectSequenceInputs(f.draft, f.version, &plan, &error), "foreign candidate mismatch accepted");
    f.draft.dialogueLines[0].audioCandidates[0].assetId = asset;
    SubtitleTrackDraft track; track.id = id(); track.revisionId = id(); track.episodeId = origin; track.language = "中文";
    SubtitleSegmentDraft segment; segment.id = id(); segment.revisionId = id(); segment.dialogueId = f.lineId; segment.candidateId = f.candidateId;
    segment.text = "原集字幕"; segment.endMilliseconds = 1000; track.segments = {segment}; f.draft.subtitleTracks = {track};
    sequence.subtitleBindings = {{id(), track.id, track.revisionId, sequenceTimelineDigest(sequence), 0, 1000, 0, true,
        SequenceSubtitleOrigin{origin, "中文"}}};
    require(collectSequenceInputs(f.draft, f.version, &plan, &error), error); const auto subtitleContext = plan.contextDigest;
    f.draft.subtitleTracks[0].segments[0].text = "原集字幕改变";
    require(collectSequenceInputs(f.draft, f.version, &plan, &error) && plan.contextDigest != subtitleContext,
        "foreign subtitle was omitted from stale context protection");
    std::cout << "PASS cross-episode candidates, source changes, language notices and external subtitle context\n";
}
void overlaps()
{
    Fixture f; auto& sequence = f.draft.editSequences[0]; auto other = sequence.audioTracks[0].clips[0];
    other.id = id(); const auto end = media::FrameTime::resampledLength(other.sourceOut - other.sourceIn, other.sourceSampleRate, 48000);
    other.startSample = end; sequence.audioTracks.append({id(), "第二路对白", false, {other}});
    SequenceInputPlan plan; QString error;
    require(collectSequenceInputs(f.draft, f.version, &plan, &error) && !issue(plan, "audio_overlap"), "adjacent audio reported as overlapping");
    sequence.audioTracks[1].clips[0].startSample--;
    require(collectSequenceInputs(f.draft, f.version, &plan, &error) && issue(plan, "audio_overlap") && issue(plan, "dialogue_overlap"),
        "one-sample overlap across tracks hidden");
    sequence.audioTracks[1].muted = true;
    require(collectSequenceInputs(f.draft, f.version, &plan, &error) && !issue(plan, "audio_overlap"), "muted track contributed overlap");
    sequence.audioTracks[1].muted = false; sequence.audioTracks[1].clips[0].muted = true;
    require(collectSequenceInputs(f.draft, f.version, &plan, &error) && !issue(plan, "audio_overlap"), "muted clip contributed overlap");
    sequence.audioTracks[1].clips[0].muted = false;
    sequence.audioTracks[1].clips[0].dialogueId.clear(); sequence.audioTracks[1].clips[0].candidateId.clear();
    require(collectSequenceInputs(f.draft, f.version, &plan, &error) && issue(plan, "audio_overlap") && !issue(plan, "dialogue_overlap"),
        "independent audio inferred as dialogue");
    std::cout << "PASS cross-track overlap warnings, half-open adjacency, mute and explicit dialogue identity\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    try { references(); snapshots(); soundAndVideoReferences(); crossEpisodeSources(); overlaps(); return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
