#include "../src/media/sequencemixsnapshot.h"
#include "../src/media/mediaworkerclient.h"
#include "../src/media/sequenceaudioreader.h"
#include "../src/project/shotmediaasset.h"
#include "../src/project/sequencefineedit.h"
#include "../src/project/sequencecut.h"
#include "../src/project/sequencegroups.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDirIterator>
#include <QFile>
#include <QElapsedTimer>
#include <QProcess>
#include <QJsonDocument>
#include <QJsonArray>
#include <QTemporaryDir>
#include <QUuid>
#include <QtEndian>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <source_location>
#include <stdexcept>
#include <thread>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

using namespace sceneforge;
using namespace sceneforge::media;
using namespace sceneforge::project;
namespace {
void require(bool ok, const QString& message, std::source_location at = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(at.line()) + ": " + message).toStdString()); }
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
QByteArray read(const QString& path)
{ QFile file(path); require(file.open(QIODevice::ReadOnly), "read " + path); return file.readAll(); }
void write(const QString& path, const QByteArray& bytes)
{ QFile file(path); require(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(), "write " + path); }
qint16 pattern(qint64 sample, int channel)
{ return qint16((sample % (channel ? 73 : 101) - (channel ? 36 : 50)) * 256); }
struct Fixture {
    QTemporaryDir root;
    ProjectInfo project;
    ProjectDraft draft;
    QString error;
    std::atomic_bool cancelled{false};
    std::shared_ptr<SequenceMediaSession> session;
    explicit Fixture(const QString& probeWorker) {
        require(root.isValid(), "fixture root"); project.id = id(); project.path = root.path();
        EpisodeDraft episode; episode.id = id(); draft.episodes.append(episode);
        QByteArray bytes(44 + 96000 * 4, '\0'); bytes.replace(0, 4, "RIFF");
        qToLittleEndian<quint32>(bytes.size() - 8, bytes.data() + 4); bytes.replace(8, 8, "WAVEfmt ");
        qToLittleEndian<quint32>(16, bytes.data() + 16); qToLittleEndian<quint16>(1, bytes.data() + 20);
        qToLittleEndian<quint16>(2, bytes.data() + 22); qToLittleEndian<quint32>(48000, bytes.data() + 24);
        qToLittleEndian<quint32>(192000, bytes.data() + 28); qToLittleEndian<quint16>(4, bytes.data() + 32);
        qToLittleEndian<quint16>(16, bytes.data() + 34); bytes.replace(36, 4, "data");
        qToLittleEndian<quint32>(bytes.size() - 44, bytes.data() + 40);
        for (qint64 i = 0; i < 96000; ++i) for (int c = 0; c < 2; ++c)
            qToLittleEndian<qint16>(pattern(i, c), bytes.data() + 44 + i * 4 + c * 2);
        const auto input = root.filePath("声音 原件.wav"); write(input, bytes);
        MediaAssetDraft asset; require(storeShotMediaAsset(root.path(), input, "audio", &asset, &error), error);
        draft.mediaAssets.append(asset); DecodedStreamProbe probe;
        require(probeMediaInWorker(probeWorker, {QDir(root.path()).filePath(asset.relativePath), asset.sha256, asset.fileSize, 0}, cancelled, &probe, &error), error);
        EditSequenceDraft sequence; sequence.sequenceId = id(); sequence.versionId = id(); sequence.revisionId = id();
        sequence.episodeId = episode.id; sequence.name = "声音 工作进程"; sequence.language = "中文"; sequence.frameRate = {30000, 1001};
        SequenceAudioClip clip; clip.id = id(); clip.source = {asset.id, probe.sha256, probe.revisionId, 0};
        clip.sourceSampleCount = probe.sampleCount; clip.sourceIn = 17; clip.sourceOut = 72017; clip.startSample = 11;
        sequence.audioTracks.append({id(), "对白", false, {clip}});
        clip.id = id(); clip.sourceIn = 111; clip.sourceOut = 48111; clip.startSample = 1001; clip.gainDb = -6;
        sequence.audioTracks.append({id(), "叠加", false, {clip}});
        clip.id = id(); clip.startSample = 48000LL * 900; clip.muted = true;
        sequence.audioTracks.append({id(), "远端静音", true, {clip}});
        draft.editSequences.append(sequence); session = std::make_shared<SequenceMediaSession>();
        require(session->prepare(project, draft, sequence.versionId, probeWorker, cancelled, &error), error);
    }
    SequenceRenderRequest request() {
        SequenceRenderRequest r; r.firstSample = 29; r.endSample = 73017;
        require(makeSequenceRenderSnapshot(*session, &r.snapshot, &error), error); return r;
    }
};
void automation(Fixture& f, const QString& probeWorker, const QString& worker)
{
    auto draft = f.draft; auto& sequence = draft.editSequences[0]; sequence.audioTracks.resize(1);
    auto& track = sequence.audioTracks[0]; auto& clip = track.clips[0];
    AudioEnvelope envelope; envelope.gainDb.keys = {{0,-12},{72000,0}};
    envelope.balance.value = -.5; envelope.fadeIn = AudioFadeRange{0,12000}; envelope.fadeOut = AudioFadeRange{60000,72000};
    clip.automation = SequenceAudioAutomation{sequenceAudioSourceStart(clip),envelope};
    track.automation = AudioEnvelope{}; track.automation->gainDb.value = -3;
    track.automation->balance.keys = {{0,0},{80000,.5}};
    const auto render = [&](const ProjectDraft& candidate, qint64 first, qint64 end) {
        auto session = std::make_shared<SequenceMediaSession>();
        require(session->prepare(f.project,candidate,sequence.versionId,probeWorker,f.cancelled,&f.error),f.error);
        SequenceMixSnapshot mix; require(mix.prepare(worker,session,first,end,f.cancelled,&f.error),f.error);
        require(mix.verifySources(f.cancelled,&f.error),f.error); return read(mix.path());
    };
    const auto original = render(draft,11,72011);
    for (qint64 i = 0; i < 72000; ++i) for (int channel = 0; channel < 2; ++channel) {
        const double fade = std::min(1.0,double(i)/12000) * std::min(1.0,double(72000-i)/12000);
        const double gain = std::pow(10.0,(-12+12*double(i)/72000-3)/20) * fade;
        const double balance = channel ? .5 : 1-.5*double(i+11)/80000;
        const double expected = pattern(i+17,channel) * gain * balance;
        require(std::abs(qFromLittleEndian<qint16>(original.constData()+i*4+channel*2)-std::lround(expected)) <= 1,
            "isolated audio automation differs from independent sample reference");
    }
    SequenceCutPlan cut;
    require(planSequenceCut(sequence,{"split",clip.id,{},21123},&cut,&f.error),f.error);
    auto split = draft; split.editSequences[0] = cut.sequence;
    require(render(split,11,72011) == original,"split restarted audio automation");
    const auto& parts = cut.sequence.audioTracks[0].clips; SequenceCutPlan merged;
    require(planSequenceCut(cut.sequence,{"merge",parts[0].id,parts[1].id,0},&merged,&f.error),f.error);
    auto joined = draft; joined.editSequences[0] = merged.sequence;
    require(render(joined,11,72011) == original,"merge changed audio automation");
    auto cropped = draft; auto& trimmed = cropped.editSequences[0].audioTracks[0].clips[0];
    trimmed.window = SequenceAudioWindow{17003,72000}; trimmed.startSample += 17003;
    require(render(cropped,17014,72011) == original.mid(17003*4),"crop restarted audio curve or track envelope");
    auto moved = draft; moved.editSequences[0].audioTracks[0].clips[0].startSample += 4800;
    const auto shifted = render(moved,4811,76811);
    require(shifted != original,"track envelope incorrectly moved with clip");
    for (qint64 i : {13000LL,31000LL,61000LL}) {
        require(qFromLittleEndian<qint16>(shifted.constData()+i*4+2) == qFromLittleEndian<qint16>(original.constData()+i*4+2),
            "moving a clip changed its source-anchored right channel envelope");
    }
    auto source = sequence; const auto groupId = id(); source.groups.append({groupId,id(),"声音单元","custom",{},QStringList{clip.id}});
    auto target = sequence; target.audioTracks.clear(); target.episodeId = id(); EditSequenceDraft reused; QStringList notices;
    require(reuseSequenceGroup(source,groupId,target,100,&reused,&notices,&f.error),f.error);
    const auto shift = reused.audioTracks[0].clips[0].startSample-clip.startSample;
    require(reused.audioTracks[0].automation->offsetSamples == -shift
        && reused.audioTracks[0].clips[0].automation == clip.automation,"cross-episode reuse lost time basis");
    auto disabled = draft; disabled.editSequences[0].audioTracks[0].automation->enabled = false;
    disabled.editSequences[0].audioTracks[0].clips[0].automation->envelope.enabled = false;
    const auto dry = render(disabled,11,72011);
    for (qint64 i = 0; i < 72000; ++i) for (int channel = 0; channel < 2; ++channel)
        require(qFromLittleEndian<qint16>(dry.constData()+i*4+channel*2) == pattern(i+17,channel),"disabled automation changed dry PCM");
    std::cout << "PASS isolated automation sample oracle, fades/balance/track gain, split/merge/crop/move/reuse and dry comparison\n";
}
void codec(Fixture& f)
{
    const auto request = f.request(); QByteArray bytes;
    require(encodeSequenceRenderRequest(request, &bytes, &f.error), f.error);
    SequenceRenderRequest roundtrip;
    require(decodeSequenceRenderRequest(bytes, &roundtrip, &f.error) && roundtrip.snapshot.sequence == request.snapshot.sequence
        && roundtrip.snapshot.contextDigest == request.snapshot.contextDigest && verifySequenceRenderSources(roundtrip.snapshot, f.cancelled, &f.error), f.error);
    auto object = QJsonDocument::fromJson(bytes).object();
    const auto rejected = [&](QJsonObject changed) {
        SequenceRenderRequest unchanged; unchanged.firstSample = -77;
        require(!decodeSequenceRenderRequest(QJsonDocument(changed).toJson(), &unchanged, &f.error)
            && unchanged.firstSample == -77 && !f.error.isEmpty(), "invalid request changed output or was accepted");
    };
    for (const auto key : {"formatVersion", "snapshot", "firstSample", "endSample", "maximumBytes"}) { auto changed = object; changed.remove(key); rejected(changed); }
    auto changed = object; changed["firstSample"] = .5; rejected(changed);
    changed = object; changed["extra"] = 1; rejected(changed);
    changed = object; changed["maximumBytes"] = 8; rejected(changed);
    auto snapshot = object["snapshot"].toObject(); const auto sources = snapshot["sources"].toArray();
    for (int mutation = 0; mutation < 9; ++mutation) {
        auto altered = snapshot; auto array = sources; auto source = array[0].toObject();
        if (mutation == 0) array = {};
        if (mutation == 1) array.append(array[0]);
        if (mutation == 2) { source["audioPath"] = f.root.filePath("foreign.wav"); array[0] = source; }
        if (mutation == 3) { source["assetId"] = id(); array[0] = source; }
        if (mutation == 4) altered["contextDigest"] = QString(64, 'X');
        if (mutation == 5) altered.remove("duckedClipIds");
        if (mutation == 6) altered["duckedClipIds"] = QJsonArray{id()};
        if (mutation == 7) { const auto clip = request.snapshot.sequence.audioTracks[0].clips[0].id; altered["duckedClipIds"] = QJsonArray{clip, clip}; }
        if (mutation == 8) altered["duckedClipIds"] = QJsonArray{false};
        altered["sources"] = array; changed = object; changed["snapshot"] = altered; rejected(changed);
    }
    SequenceRenderRequest unchanged; unchanged.firstSample = -77;
    require(!decodeSequenceRenderRequest(QByteArray(maximumSequenceRequestBytes + 1, ' '), &unchanged, &f.error)
        && unchanged.firstSample == -77, "oversized request accepted");
    auto invalid = request.snapshot;
    platform::MediaTemporaryDirectory cache("sequence-audio"), original("media-check");
    require(cache.isValid() && original.isValid(), "alternate source directories");
    require(QFile::copy(invalid.sources[0].audioPath, cache.filePath("decoded.wav.part")), "stage partial cache");
    invalid.sources[0].audioPath = cache.filePath("decoded.wav.part");
    require(!validateSequenceRenderSnapshot(invalid, &f.error), "unpublished partial cache accepted as completed source");
    invalid = request.snapshot; auto another = invalid.sources[0];
    require(QFile::copy(another.originalPath, original.filePath("original.wav")), "copy same asset to different original path");
    another.originalPath = original.filePath("original.wav"); another.probe.streamIndex = 1;
    another.probe.revisionId = decodedProbeRevision(another.probe); invalid.sources.append(another);
    require(!validateSequenceRenderSnapshot(invalid, &f.error) && f.error.contains(QStringLiteral("同一素材")),
        "same asset used different original paths for its streams");
    std::cout << "PASS render snapshot/request roundtrip, exact source set, strict fields, foreign paths and size budgets\n";
}
void ducking(Fixture& f, const QString& probeWorker, const QString& worker)
{
    auto draft = f.draft; auto& sequence = draft.editSequences[0];
    auto& voice = sequence.audioTracks[0].clips[0];
    voice.dialogueId = id(); voice.candidateId = id(); voice.startSample = 12011; voice.sourceOut = voice.sourceIn + 24000;
    auto other = voice; other.id = id(); other.startSample = 30011;
    sequence.audioTracks[0].clips.append(other);
    auto& music = sequence.audioTracks[1].clips[0]; music.startSample = 0; music.sourceOut = music.sourceIn + 72000;
    SoundCueDraft cue; cue.id = id(); cue.episodeId = sequence.episodeId; cue.title = "避让音乐"; cue.duckForDialogue = true;
    SoundCandidateDraft candidate; candidate.id = id(); candidate.assetId = music.source.assetId;
    candidate.format = {2, 48000, 16, 4, 96000, 44, 96000 * 4}; candidate.firstFrame = music.sourceIn; candidate.endFrame = music.sourceOut;
    candidate.status = "accepted"; candidate.rightsStatus = "authorized"; candidate.directionSnapshot = soundDirectionSnapshot(cue);
    cue.candidates.append(candidate); music.soundCueId = cue.id; music.candidateId = candidate.id; draft.soundCues.append(cue);
    auto session = std::make_shared<SequenceMediaSession>();
    require(session->prepare(f.project, draft, sequence.versionId, probeWorker, f.cancelled, &f.error), f.error);
    SequenceRenderSnapshot snapshot; require(makeSequenceRenderSnapshot(*session, &snapshot, &f.error), f.error);
    require(snapshot.duckedClipIds == QSet<QString>{music.id}, "ducked clip not captured from sound cue");
    auto switched = draft; switched.soundCues.last().duckForDialogue = false;
    require(!session->matchesContext(f.project, switched), "duck toggle retained old session");
    switched = draft; switched.soundCues.clear(); SequenceInputPlan missing;
    require(collectSequenceInputs(switched, sequence.versionId, &missing, &f.error) && missing.duckedClipIds.isEmpty(),
        "missing sound cue silently retained ducking");
    constexpr qint64 ramp = 960;
    constexpr double gate = 0.015848931924611134;
    constexpr double knee = 0.25;
    const auto dialogueTarget = [](qint64 sample) {
        double left = 0.0, right = 0.0;
        for (const auto start : {12011LL, 30011LL}) {
            if (sample >= start && sample < start + 24000) {
                left += double(pattern(sample - start + 17, 0)) / 32768.0;
                right += double(pattern(sample - start + 17, 1)) / 32768.0;
            }
        }
        const auto level = std::max(std::abs(left), std::abs(right));
        return std::clamp((level - gate) / (knee - gate), 0.0, 1.0);
    };
    const auto duckGainAt = [&](qint64 sample) {
        const auto leftBegin = sample - ramp, leftEnd = sample + 1;
        const auto rightBegin = sample + 1, rightEnd = sample + ramp + 1;
        double activeWeight = 0.0, weighted = 0.0;
        for (qint64 position = leftBegin; position < leftEnd; ++position) {
            const auto target = dialogueTarget(position);
            activeWeight += target; weighted += target * double(position - (leftBegin - 1));
        }
        for (qint64 position = rightBegin; position < rightEnd; ++position) {
            const auto target = dialogueTarget(position);
            activeWeight += target; weighted += target * double(rightEnd - position);
        }
        const auto amount = activeWeight > 1e-12
            ? std::clamp(weighted / (double(ramp + 1) * activeWeight), 0.0, 1.0) : 0.0;
        return 1.0 - .75 * amount;
    };
    SequenceAudioReader reader(std::make_shared<const SequenceRenderSnapshot>(snapshot));
    for (qint64 start : {54011LL, 0LL, 11051LL, 12011LL, 30011LL, 53900LL, 71000LL, 11050LL, 12010LL}) {
        std::vector<StereoSample> block;
        require(reader.readTrack(1, start, 1501, f.cancelled, &block, &f.error), f.error);
        for (int i = 0; i < 1501; ++i) for (int channel = 0; channel < 2; ++channel) {
            const auto sample = start + i;
            const auto expected = sample < 72000 ? pattern(sample + 111, channel) / 32768.0 * std::pow(10., -.3) * duckGainAt(sample) : 0;
            require(std::abs(block[i][channel] - expected) < 1e-9,
                QStringLiteral("random/block duck envelope differs at sample %1 channel %2: actual %3 expected %4")
                    .arg(sample).arg(channel).arg(block[i][channel], 0, 'g', 17).arg(expected, 0, 'g', 17));
        }
    }
    for (int mode = 0; mode < 4; ++mode) {
        auto changed = snapshot;
        if (mode == 0) changed.sequence.audioTracks[0].muted = true;
        if (mode == 1) for (auto& clip : changed.sequence.audioTracks[0].clips) clip.muted = true;
        if (mode == 2) changed.duckedClipIds.clear();
        if (mode == 3) for (auto& clip : changed.sequence.audioTracks[0].clips) { clip.dialogueId.clear(); clip.candidateId.clear(); }
        SequenceAudioReader unattenuated(std::make_shared<const SequenceRenderSnapshot>(changed)); std::vector<StereoSample> block;
        require(unattenuated.readTrack(1, 12011, 501, f.cancelled, &block, &f.error), f.error);
        for (int i = 0; i < 501; ++i) for (int channel = 0; channel < 2; ++channel)
            require(std::abs(block[i][channel] - pattern(12011 + i + 111, channel) / 32768.0 * std::pow(10., -.3)) < 1e-9,
                "muted/disabled/unassigned dialogue still attenuated music");
    }
    auto invalid = snapshot; invalid.duckedClipIds.insert(snapshot.sequence.audioTracks[0].clips[0].id);
    require(!validateSequenceRenderSnapshot(invalid, &f.error), "dialogue accepted as ducking target");
    SequenceMixSnapshot preview;
    require(preview.prepare(worker, session, 29, 73017, f.cancelled, &f.error), f.error);
    const auto bytes = read(preview.path()); int maximumError = 0;
    for (qint64 i = 0; i < 73017 - 29; ++i) for (int channel = 0; channel < 2; ++channel) {
        const auto sample = i + 29;
        double expected = sample < 72000 ? pattern(sample + 111, channel) * std::pow(10., -.3) * duckGainAt(sample) : 0;
        if (sample >= 12011 && sample < 36011) expected += pattern(sample - 12011 + 17, channel);
        if (sample >= 30011 && sample < 54011) expected += pattern(sample - 30011 + 17, channel);
        maximumError = std::max(maximumError, int(std::abs(qFromLittleEndian<qint16>(bytes.constData() + i * 4 + channel * 2) - std::lround(expected))));
    }
    require(maximumError <= 1 && preview.verifySources(f.cancelled, &f.error), "isolated ducked mix differs from oracle: " + f.error);
    std::cout << "PASS actual worker ducking, overlapping dialogues, 20ms boundaries, random/block reads, mute/disable/source invalidation; max_error=" << maximumError << '\n';
}
void workerSuccess(Fixture& f, const QString& worker)
{
    const auto request = f.request(); QString output;
    {
        SequenceMixSnapshot preview;
        require(preview.prepare(worker, f.session, request.firstSample, request.endSample, f.cancelled, &f.error), f.error);
        output = preview.path(); const auto bytes = read(output); const auto receipt = preview.receipt();
        require(bytes.size() == (request.endSample - request.firstSample) * 4 && receipt.clippedSamples == 0
            && receipt.peak > 0 && receipt.firstSample == request.firstSample && preview.format().sampleRate == 48000, "invalid preview scope/format/stats");
        int maximumError = 0;
        for (qint64 i = 0; i < receipt.sampleCount; ++i) for (int c = 0; c < 2; ++c) {
            const auto sample = i + request.firstSample; double expected = 0;
            if (sample >= 11 && sample < 72011) expected += pattern(sample - 11 + 17, c);
            if (sample >= 1001 && sample < 49001) expected += pattern(sample - 1001 + 111, c) * std::pow(10., -.3);
            maximumError = std::max(maximumError, int(std::abs(qFromLittleEndian<qint16>(bytes.constData() + i * 4 + c * 2) - std::lround(expected))));
        }
        require(maximumError <= 1 && preview.verifySources(f.cancelled, &f.error), "worker PCM differs from independent sample reference: " + f.error);
        require(preview.matchesContext(f.project, f.draft), "current context rejected");
        auto edited = f.draft; edited.editSequences[0].audioTracks[0].clips[0].gainDb = 3;
        require(!preview.matchesContext(f.project, edited), "changed sequence accepted old preview");
        require(!preview.prepare(worker, f.session, 0, 100, f.cancelled, &f.error) && preview.path() == output && read(output) == bytes, "completed preview overwritten");
        auto tampered = bytes; tampered[0] ^= 1; write(output, tampered);
        require(!preview.verifySources(f.cancelled, &f.error), "tampered output retained successful verification"); write(output, bytes);
        std::cout << "PASS isolated worker sample oracle max_error=" << maximumError << " range_samples=" << receipt.sampleCount << " context/final verification\n";
    }
    require(!QFileInfo::exists(output), "preview directory leaked");
}
void audioProcessorBypass(Fixture& f, const QString& probeWorker, const QString& worker)
{
    auto draft=f.draft; auto& sequence=draft.editSequences[0]; sequence.audioTracks.resize(1);
    auto effect=defaultSequenceAudioEffect("eqHigh",id()); effect.parameters["frequency"]=1000; effect.parameters["gainDb"]=12;
    sequence.audioTracks[0].effects.append(effect);
    auto session=std::make_shared<SequenceMediaSession>();
    require(session->prepare(f.project,draft,sequence.versionId,probeWorker,f.cancelled,&f.error),f.error);
    SequenceMixSnapshot processed,bypassed;
    require(processed.prepare(worker,session,0,19200,f.cancelled,&f.error),f.error);
    require(bypassed.prepare(worker,session,0,19200,f.cancelled,&f.error,180000,2LL*1024*1024*1024,{},true),f.error);
    const auto processedPcm=read(processed.path()), dryPcm=read(bypassed.path());
    require(processedPcm.size()==dryPcm.size()&&processedPcm!=dryPcm,"temporary processor bypass did not produce an unprocessed comparison mix");
    require(processed.verifySources(f.cancelled,&f.error)&&bypassed.verifySources(f.cancelled,&f.error),f.error);
    require(sequence.audioTracks[0].effects[0].enabled&&session->plan()->sequence.audioTracks[0].effects[0].enabled,
        "comparison bypass modified the saved edit or media session");
    std::cout << "PASS temporary before/after sequence-mix comparison, effect bypass is non-destructive\n";
}
void signedHandleWorker(Fixture& f, const QString& probeWorker, const QString& worker)
{
    auto draft = f.draft; auto& sequence = draft.editSequences[0]; SequenceFineEditPlan plan;
    require(planSequenceFineEdit(sequence, {"slip", sequence.audioTracks[0].clips[0].id, {}, -11, {}}, &plan, &f.error), f.error);
    sequence = plan.sequence;
    auto session = std::make_shared<SequenceMediaSession>();
    require(session->prepare(f.project, draft, sequence.versionId, probeWorker, f.cancelled, &f.error), f.error);
    SequenceMixSnapshot preview;
    require(preview.prepare(worker, session, 0, 73017, f.cancelled, &f.error), f.error);
    const auto bytes = read(preview.path()); int maximumError = 0;
    require(bytes.size() == 73017 * 4, "signed handle worker returned wrong length");
    for (qint64 sample = 0; sample < 73017; ++sample) for (int channel = 0; channel < 2; ++channel) {
        double expected = sample >= 11 && sample < 72011 ? pattern(sample - 11 + 6, channel) : 0;
        if (sample >= 1001 && sample < 49001) expected += pattern(sample - 1001 + 111, channel) * std::pow(10., -.3);
        maximumError = std::max(maximumError, int(std::abs(qFromLittleEndian<qint16>(bytes.constData() + sample * 4 + channel * 2) - std::lround(expected))));
    }
    require(maximumError <= 1 && preview.verifySources(f.cancelled, &f.error) && preview.matchesContext(f.project, draft),
        "format-13 signed audio handle failed isolated PCM oracle: " + f.error);
    std::cout << "PASS isolated signed audio handle, independent original sample oracle, context and source verification; max_error=" << maximumError << '\n';
}
void directRequest(Fixture& f, const QString& worker)
{
    const auto request = f.request(); QByteArray bytes; require(encodeSequenceRenderRequest(request, &bytes, &f.error), f.error);
    platform::MediaTemporaryDirectory directory("sequence-render"); require(directory.isValid(), "request directory");
    write(directory.filePath("request.json"), bytes);
    QJsonObject output{{"sentinel", 1}};
    for (const auto* name : {"preview.pcm", "preview.pcm.part"}) {
        const auto path = directory.filePath(name); write(path, "keep-old-file");
        require(!runMediaWorker(worker, directory.filePath("request.json"), {}, 15000, f.cancelled, &output, &f.error)
            && output == QJsonObject{{"sentinel", 1}} && read(path) == "keep-old-file", "worker replaced preexisting output/staging");
        require(QFile::remove(path), "remove fixture old file");
    }
    const auto original = request.snapshot.sources[0].audioPath; const auto saved = read(original); auto changed = saved; changed[100] ^= 1; write(original, changed);
    require(!runMediaWorker(worker, directory.filePath("request.json"), {}, 15000, f.cancelled, &output, &f.error)
        && !QFileInfo::exists(directory.filePath("preview.pcm")), "worker accepted same-size stale audio cache"); write(original, saved);
    require(runMediaWorker(worker, directory.filePath("request.json"), {}, 15000, f.cancelled, &output, &f.error), f.error);
    require(QFileInfo::exists(directory.filePath("preview.pcm")) && !QFileInfo::exists(directory.filePath("preview.pcm.part")), "retry failed to publish complete output");
    std::cout << "PASS old target/staging preservation, stale cache rejection and successful independent retry\n";
}
void monoWorker(Fixture& f, const QString& probeWorker, const QString& worker)
{
    auto draft = f.draft; draft.editSequences[0].channels = 1;
    auto session = std::make_shared<SequenceMediaSession>();
    require(session->prepare(f.project, draft, draft.editSequences[0].versionId, probeWorker, f.cancelled, &f.error), f.error);
    constexpr qint64 first = 29, end = 73017, byteCount = (end - first) * 2;
    SequenceMixSnapshot rejected;
    require(!rejected.prepare(worker, session, first, end, f.cancelled, &f.error, 15000, byteCount - 1)
        && rejected.path().isEmpty(), "mono output exceeded byte budget");
    SequenceMixSnapshot preview;
    require(preview.prepare(worker, session, first, end, f.cancelled, &f.error, 15000, byteCount), f.error);
    const auto bytes = read(preview.path());
    require(bytes.size() == byteCount && preview.receipt().byteCount == byteCount
        && preview.format().channels == 1 && preview.format().frameBytes == 2
        && preview.receipt().sampleCount == end - first, "mono receipt or device format retained stereo extent");
    int maximumError = 0;
    for (qint64 i = 0; i < end - first; ++i) {
        const auto sample = i + first; double expected = 0;
        // 直接从左右不同的原录音计算输出，不以渲染器作为参考。
        for (int channel = 0; channel < 2; ++channel) {
            if (sample >= 11 && sample < 72011) expected += .5 * pattern(sample - 11 + 17, channel);
            if (sample >= 1001 && sample < 49001) expected += .5 * pattern(sample - 1001 + 111, channel) * std::pow(10., -.3);
        }
        maximumError = std::max(maximumError,
            int(std::abs(qFromLittleEndian<qint16>(bytes.constData() + i * 2) - std::lround(expected))));
    }
    require(maximumError <= 1 && preview.verifySources(f.cancelled, &f.error), "mono worker mix differs from independent oracle: " + f.error);
    SequenceRenderRequest request; request.firstSample = first; request.endSample = end; request.maximumBytes = byteCount;
    require(makeSequenceRenderSnapshot(*session, &request.snapshot, &f.error), f.error);
    QByteArray encoded; require(encodeSequenceRenderRequest(request, &encoded, &f.error), f.error);
    const auto digest = QCryptographicHash::hash(encoded, QCryptographicHash::Sha256);
    auto receipt = sequenceMixReceiptJson(preview.receipt(), digest); receipt["byteCount"] = byteCount * 2;
    SequenceMixReceipt unchanged; unchanged.firstSample = -77;
    require(!readSequenceMixReceipt(receipt, request, digest, &unchanged, &f.error) && unchanged.firstSample == -77,
        "stereo-sized receipt accepted for mono request");
    std::cout << "PASS mono isolated worker, independent channel average, exact budget, PCM format, receipt and source verification; max_error=" << maximumError << '\n';
}
void copyBundle(const QString& source, const QString& target)
{
    require(QDir().mkpath(target), "bundle root"); QDirIterator it(source, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next(); const auto destination = QDir(target).filePath(QDir(source).relativeFilePath(it.filePath()));
        require(QDir().mkpath(QFileInfo(destination).absolutePath()) && QFile::copy(it.filePath(), destination), "copy isolated dependency");
    }
}
void failures(Fixture& f, const QString& worker, const QString& stub)
{
    const auto bundle = f.root.filePath("独立 组件"); copyBundle(QFileInfo(worker).absolutePath(), bundle);
    const auto isolatedWorker = QDir(bundle).filePath(QFileInfo(worker).fileName());
    const auto module = QDir(bundle).filePath("modules/libmltcore.dll");
    require(QFile::rename(module, module + ".away"), "hide core module");
    SequenceMixSnapshot preview;
    require(!preview.prepare(isolatedWorker, f.session, 0, 2000, f.cancelled, &f.error, 15000) && preview.path().isEmpty(), "missing core fell back to development plugins");
    const auto renamed = QDir(bundle).filePath("RenamedSequenceWorker.exe"); require(QFile::copy(isolatedWorker, renamed), "copy renamed worker");
    platform::MediaTemporaryDirectory requestDirectory("sequence-render"); QByteArray requestBytes;
    require(requestDirectory.isValid() && encodeSequenceRenderRequest(f.request(), &requestBytes, &f.error), f.error);
    write(requestDirectory.filePath("request.json"), requestBytes); QJsonObject response;
    require(!runMediaWorker(renamed, requestDirectory.filePath("request.json"), {}, 15000, f.cancelled, &response, &f.error)
        && f.error.contains(QStringLiteral("固定模块")), "worker bypassed its own module validation");
    require(QFile::rename(module + ".away", module), "restore core module");
    const auto runtime = QDir(bundle).filePath("libmlt-7.dll");
    require(QFile::rename(runtime, runtime + ".away"), "hide runtime");
    require(!preview.prepare(isolatedWorker, f.session, 0, 2000, f.cancelled, &f.error, 15000)
        && f.error.contains(QStringLiteral("运行库")) && preview.path().isEmpty(), "missing runtime not rejected before starting");
    require(QFile::rename(runtime + ".away", runtime), "restore runtime");
    const auto original = f.session->originalPath(f.draft.mediaAssets[0].id); const auto saved = read(original);
    for (const auto* mode : {"invalid", "oversized", "wrong-context", "wrong-sha", "wrong-range", "fractional", "truncated", "source-changed", "timeout"}) {
        const auto fake = QDir(bundle).filePath(QString::fromLatin1(mode) + ".exe"); require(QFile::copy(stub, fake), "copy protocol fault helper");
        require(!preview.prepare(fake, f.session, 29, 2029, f.cancelled, &f.error, mode == QString("timeout") ? 1000 : 15000)
            && preview.path().isEmpty() && !f.error.isEmpty(), "fault worker output accepted: " + QString::fromLatin1(mode));
        if (mode == QString("source-changed")) { require(read(original) != saved, "fault helper did not change source"); write(original, saved); }
    }
    f.cancelled = true;
    require(!preview.prepare(isolatedWorker, f.session, 0, 1000, f.cancelled, &f.error) && preview.path().isEmpty(), "pre-cancel ignored"); f.cancelled = false;
    require(!preview.prepare(isolatedWorker, f.session, 0, 2000, f.cancelled, &f.error, 15000, 7999), "output budget ignored");
    require(preview.prepare(isolatedWorker, f.session, 0, 2000, f.cancelled, &f.error, 15000), f.error);
    std::cout << "PASS missing module, malformed/oversized/stale/short receipts, source change, timeout/cancel and recovery\n";
}
void inFlightCancellation(Fixture& f, const QString& worker)
{
    QString runningDirectory;
    const auto baseline = QDir(platform::mediaTemporaryRoot()).entryList({"job-*"}, QDir::Dirs | QDir::NoDotAndDotDot);
    std::jthread observer([&](std::stop_token stop) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
        while (!stop.stop_requested() && std::chrono::steady_clock::now() < deadline) {
            const QDir root(platform::mediaTemporaryRoot());
            for (const auto& name : root.entryList({"job-*"}, QDir::Dirs | QDir::NoDotAndDotDot)) {
                if (baseline.contains(name)) continue;
                const auto path = root.filePath(name); const QFileInfo part(QDir(path).filePath("preview.pcm.part"));
                if (part.size() > 0) { runningDirectory = path; f.cancelled = true; return; }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    });
    SequenceMixSnapshot preview;
    const bool result = preview.prepare(worker, f.session, 0, 48000LL * 900, f.cancelled, &f.error, 20000);
    observer.request_stop(); observer.join();
    require(!runningDirectory.isEmpty() && f.cancelled && !result && preview.path().isEmpty()
        && !QFileInfo::exists(runningDirectory), "in-flight cancellation did not discard partial task");
    f.cancelled = false; require(preview.prepare(worker, f.session, 11, 1011, f.cancelled, &f.error), f.error);
    std::cout << "PASS actual rendering cancellation after nonempty staging file, cleanup and retry\n";
}
void parentExit(Fixture& f, const QString& stub)
{
#ifdef Q_OS_WIN
    const auto fake = f.root.filePath("独立 组件/lifetime.exe"); require(QFile::copy(stub, fake), "copy lifetime helper");
    platform::MediaTemporaryDirectory directory("sequence-render"); require(directory.isValid(), "lifetime request directory");
    write(directory.filePath("request.json"), "{}");
    QProcess parent;
    parent.start(QCoreApplication::applicationFilePath(), {"--parent", fake, directory.filePath("request.json")});
    require(parent.waitForStarted(5000), "start lifetime parent");
    QElapsedTimer clock; clock.start();
    while (QFileInfo(directory.filePath("preview.pcm.part")).size() == 0 && clock.elapsed() < 5000) parent.waitForFinished(10);
    const auto pid = read(directory.filePath("preview.pcm.part")).toULong();
    HANDLE process = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    require(process != nullptr, "child lifetime handle");
    const auto before = WaitForSingleObject(process, 0);
    parent.kill(); const bool parentEnded = parent.waitForFinished(5000);
    const auto after = WaitForSingleObject(process, 5000); CloseHandle(process);
    require(before == WAIT_TIMEOUT && parentEnded && parent.exitStatus() == QProcess::CrashExit && after == WAIT_OBJECT_0,
        "abnormal parent exit left a running media worker");
    std::cout << "PASS actual parent termination kills its already-running media worker\n";
#else
    Q_UNUSED(f); Q_UNUSED(stub);
#endif
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    if (app.arguments().size() == 4 && app.arguments()[1] == "--parent") {
        std::atomic_bool cancelled{false}; QJsonObject output; QString error;
        return runMediaWorker(app.arguments()[2], app.arguments()[3], {}, 30000, cancelled, &output, &error) ? 0 : 1;
    }
    try {
        require(app.arguments().size() == 4, "probe worker, render worker and fault helper required");
        Fixture fixture(app.arguments()[1]); codec(fixture);
        workerSuccess(fixture, app.arguments()[2]); directRequest(fixture, app.arguments()[2]);
        audioProcessorBypass(fixture,app.arguments()[1],app.arguments()[2]);
        qputenv("MLT_REPOSITORY", "Z:/invalid-development-plugin-path"); qputenv("MLT_PROFILES_PATH", "Z:/invalid-profiles");
        signedHandleWorker(fixture, app.arguments()[1], app.arguments()[2]);
        automation(fixture, app.arguments()[1], app.arguments()[2]);
        monoWorker(fixture, app.arguments()[1], app.arguments()[2]);
        ducking(fixture, app.arguments()[1], app.arguments()[2]);
        failures(fixture, app.arguments()[2], app.arguments()[3]); inFlightCancellation(fixture, app.arguments()[2]);
        parentExit(fixture, app.arguments()[3]);
        require(fixture.session->verifySources(fixture.cancelled, &fixture.error), fixture.error); return 0;
    } catch (const std::exception& exception) { std::cerr << exception.what() << '\n'; return 1; }
}
