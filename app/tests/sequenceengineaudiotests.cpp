#include "../src/project/sequencesyncplan.h"
#include "../src/media/sequencemltaudiograph.h"
#include "../src/media/sequencemixfile.h"
#include "../src/media/sequencemixrender.h"
#include "../src/media/sequencedialogueanalysis.h"
#include "../src/project/shotmediaasset.h"
#include "../src/project/sequencecut.h"
#include "../src/project/sequenceassembly.h"
#include "../src/project/sequencefineedit.h"
#include <Mlt.h>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>
#include <QUuid>
#include <QtEndian>
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <map>
#include <random>
#include <source_location>
#include <stdexcept>

using namespace sceneforge;
using namespace sceneforge::media;
using namespace sceneforge::project;
namespace {
void require(bool condition, const QString& message, std::source_location location = std::source_location::current())
{ if (!condition) throw std::runtime_error((QString::number(location.line()) + ": " + message).toStdString()); }
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
qint16 pattern(qint64 sample, int channel)
{ return static_cast<qint16>((sample % (channel ? 83 : 101) - (channel ? 41 : 50)) * (channel ? 64 : 128)); }
void wave(const QString& path, int rate, bool constant, bool toneNoise = false)
{
    const qint64 samples = 3LL * rate; QByteArray bytes(44 + samples * 4, '\0');
    bytes.replace(0, 4, "RIFF"); qToLittleEndian<quint32>(bytes.size() - 8, bytes.data() + 4); bytes.replace(8, 8, "WAVEfmt ");
    qToLittleEndian<quint32>(16, bytes.data() + 16); qToLittleEndian<quint16>(1, bytes.data() + 20);
    qToLittleEndian<quint16>(2, bytes.data() + 22); qToLittleEndian<quint32>(rate, bytes.data() + 24);
    qToLittleEndian<quint32>(rate * 4, bytes.data() + 28); qToLittleEndian<quint16>(4, bytes.data() + 32);
    qToLittleEndian<quint16>(16, bytes.data() + 34); bytes.replace(36, 4, "data"); qToLittleEndian<quint32>(samples * 4, bytes.data() + 40);
    std::mt19937 noise(77123);
    std::uniform_real_distribution<double> white(-1.0, 1.0);
    for (qint64 i = 0; i < samples; ++i) for (int c = 0; c < 2; ++c) {
        const qint16 value = toneNoise
            ? qint16(std::clamp(std::lround((.25 * std::sin(2.0 * 3.14159265358979323846 * 1000.0 * i / rate)
                + .04 * white(noise)) * 32767.0), -32768L, 32767L))
            : constant ? qint16(4096) : pattern(i, c);
        qToLittleEndian<qint16>(value, bytes.data() + 44 + i * 4 + c * 2);
    }
    QFile file(path); require(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(), "write wave fixture");
}
struct Fixture {
    QTemporaryDir root;
    ProjectInfo project;
    ProjectDraft draft;
    QString worker, error;
    QList<DecodedStreamProbe> probes;
    std::atomic_bool cancelled{false};
    explicit Fixture(QString path, bool patterned = false, bool toneNoise = false) : worker(std::move(path))
    {
        project.id = id(); project.path = root.path();
        EpisodeDraft episode; episode.id = id(); draft.episodes.append(episode);
        for (int n = 0; n < 2; ++n) {
            const auto source = root.filePath(QString::number(n) + ".wav"); wave(source, n ? 44100 : 48000, n == 1 && !patterned, toneNoise && n == 0);
            MediaAssetDraft asset; require(storeShotMediaAsset(root.path(), source, "audio", &asset, &error), error);
            draft.mediaAssets.append(asset); DecodedStreamProbe probe;
            require(probeMediaInWorker(worker, {QDir(root.path()).filePath(asset.relativePath), asset.sha256, asset.fileSize, 0},
                cancelled, &probe, &error), error); probes.append(probe);
        }
    }
    void sequence(FrameRate rate, qint64 shift = 0)
    {
        draft.editSequences.clear(); EditSequenceDraft sequence;
        sequence.sequenceId = id(); sequence.versionId = id(); sequence.revisionId = id(); sequence.episodeId = draft.episodes[0].id;
        sequence.name = "Actual multitrack sequence"; sequence.language = "中文"; sequence.frameRate = rate;
        const auto clip = [&](int asset, qint64 first, qint64 length, qint64 start, double gain) {
            SequenceAudioClip result; result.id = id(); result.source = {draft.mediaAssets[asset].id, probes[asset].sha256, probes[asset].revisionId, 0};
            result.sourceSampleRate = probes[asset].sampleRate; result.sourceSampleCount = probes[asset].sampleCount;
            result.sourceIn = first; result.sourceOut = first + length; result.startSample = start + shift; result.gainDb = gain; return result;
        };
        auto muted = clip(0, 0, 48000, 96000, 12); muted.muted = true;
        sequence.audioTracks.append({id(), "Voice", false, {clip(0, 17, 48000, 11, 0), clip(0, 200, 48000, 24017, -6), muted}});
        sequence.audioTracks.append({id(), "Music", false, {clip(1, 37, 44100, 123, -12)}});
        sequence.audioTracks.append({id(), "Muted", true, {clip(0, 0, 48000, 0, 12)}});
        draft.editSequences.append(sequence);
    }
    std::shared_ptr<SequenceMediaSession> prepare(SequencePreparationLimits limits = {})
    {
        auto session = std::make_shared<SequenceMediaSession>();
        if (!session->prepare(project, draft, draft.editSequences[0].versionId, worker, cancelled, &error, limits)) require(false, error);
        require(session->matchesContext(project, draft) && session->verifySources(cancelled, &error), error);
        return session;
    }
};
double expected(qint64 sample, int channel)
{
    double result = 0;
    if (sample >= 11 && sample < 48011) result += pattern(17 + sample - 11, channel) / 32768.0;
    if (sample >= 24017 && sample < 72017) result += pattern(200 + sample - 24017, channel) / 32768.0 * std::pow(10.0, -6.0 / 20.0);
    if (sample >= 123 && sample < 48123) result += .125 * std::pow(10.0, -12.0 / 20.0);
    return result;
}
void render(Fixture& f, FrameRate rate, qint64 shift)
{
    f.sequence(rate, shift); auto session = f.prepare();
    require(session->audioBytes() == 88 + (f.probes[0].sampleCount + f.probes[1].sampleCount) * 8, "cache budget counted duplicate clips");
    auto cancel = std::make_shared<std::atomic_bool>(false); SequenceMltAudioGraph graph;
    require(graph.prepare(session, cancel, &f.error), f.error);
    const FrameTime clock(rate); const auto firstFrame = shift ? clock.frameAtSample(shift, 48000) - 1 : 0;
    require(graph.contentSamples() == shift + 144000 && graph.frameCount() == clock.frameAtSample(shift + 143999, 48000) + 1,
        "sequence duration or final frame rounding changed");
    std::vector<qint64> positions;
    for (auto frame = firstFrame; frame < graph.frameCount(); ++frame) positions.push_back(frame);
    auto shuffled = positions; std::mt19937 random(5007); std::shuffle(shuffled.begin(), shuffled.end(), random);
    positions.insert(positions.end(), shuffled.begin(), shuffled.end());
    double maximumError = 0;
    for (const auto frame : positions) {
        SequenceAudioBlock output;
        require(graph.readFrame(frame, &output, &f.error), f.error);
        require(output.firstSample == clock.sampleAt(frame, 48000) && output.sampleCount == clock.sampleAt(frame + 1, 48000) - output.firstSample
            && output.pcm.size() == output.sampleCount * 8, "MLT frame used a different sample boundary");
        for (qint64 i = 0; i < output.sampleCount; ++i) for (int channel = 0; channel < 2; ++channel) {
            const auto value = std::bit_cast<float>(qFromLittleEndian<quint32>(output.pcm.constData() + i * 8 + channel * 4));
            maximumError = std::max(maximumError, std::abs(value - expected(output.firstSample + i - shift, channel)));
        }
    }
    require(maximumError < 2e-7, "actual MLT mixture differs from independent per-sample reference: " + QString::number(maximumError, 'g', 12));
    SequenceAudioBlock unchanged; unchanged.firstSample = -123;
    require(!graph.readFrame(graph.frameCount(), &unchanged, &f.error) && unchanged.firstSample == -123, "invalid frame overwrote output");
    *cancel = true; require(!graph.readFrame(firstFrame, &unchanged, &f.error), "cancelled graph rendered");
    *cancel = false; require(!graph.readFrame(firstFrame, &unchanged, &f.error), "cancelled graph silently resumed");
    SequenceMltAudioGraph retry; require(retry.prepare(session, cancel, &f.error) && retry.readFrame(firstFrame, &unchanged, &f.error), f.error);
    const auto* cache = session->audio(f.draft.mediaAssets[0].id, 0); const auto cachePath = cache->path();
    require(QFile::rename(cachePath, cachePath + ".away"), "temporarily hide owned cache");
    const auto active = clock.frameAtSample(shift + 24018, 48000);
    require(!retry.readFrame(active, &unchanged, &f.error), "missing cache converted to silent success");
    require(QFile::rename(cachePath + ".away", cachePath), "restore owned cache");
    require(!retry.readFrame(active, &unchanged, &f.error), "source failure did not remain latched");
    require(session->verifySources(f.cancelled, &f.error), f.error);
    SequenceMltAudioGraph completed;
    require(completed.prepare(session, cancel, &f.error) && completed.readFrame(firstFrame, &unchanged, &f.error)
        && completed.finish(&f.error), f.error);
    unchanged.firstSample = -123;
    require(!completed.readFrame(firstFrame, &unchanged, &f.error) && unchanged.firstSample == -123
        && !completed.finish(&f.error), "completed graph resumed or finalized twice");
    std::cout << "PASS actual MLT rate=" << rate.numerator << '/' << rate.denominator << " shift=" << shift
        << " frames=" << positions.size() << " max_error=" << maximumError << " overlap/mute/gain/trim/gap/random/cancel/source-failure\n";
}
void automationResample(Fixture& f)
{
    f.sequence({30000,1001}); auto track = f.draft.editSequences[0].audioTracks[1];
    auto& clip = track.clips[0]; clip.gainDb = 0;
    AudioEnvelope envelope; envelope.gainDb.keys = {{0,-12},{48000,0}};
    envelope.fadeIn = AudioFadeRange{0,12000}; envelope.balance.value = .25;
    clip.automation = SequenceAudioAutomation{sequenceAudioSourceStart(clip),envelope};
    f.draft.editSequences[0].audioTracks = {track};
    const auto render = [&]() {
        auto session = f.prepare(); auto cancel = std::make_shared<std::atomic_bool>(false); SequenceMltAudioGraph graph;
        require(graph.prepare(session,cancel,&f.error),f.error); QByteArray result;
        for (qint64 frame = 0; frame < graph.frameCount(); ++frame) {
            SequenceAudioBlock block; require(graph.readFrame(frame,&block,&f.error),f.error); result.append(block.pcm);
        }
        return result;
    };
    const auto original = render();
    for (qint64 i = 0; i < 48000; ++i) for (int channel = 0; channel < 2; ++channel) {
        const double expected = .125 * std::pow(10.0,(-12+12*double(i)/48000)/20) * std::min(1.0,double(i)/12000) * (channel ? 1 : .75);
        const auto actual = std::bit_cast<float>(qFromLittleEndian<quint32>(original.constData()+(i+123)*8+channel*4));
        require(std::abs(actual-expected) < 2e-7,"44100 Hz automation differs from independent float reference");
    }
    SequenceCutPlan cut;
    require(planSequenceCut(f.draft.editSequences[0],{"split",clip.id,{},24126},&cut,&f.error),f.error);
    f.draft.editSequences[0] = cut.sequence;
    require(render() == original,"44100 Hz split changed fractional resampling/automation phase");
    std::cout << "PASS actual 44100 Hz automation, independent float samples and exact split phase\n";
}
void actualTrackProcessors(Fixture& f)
{
    const auto render = [&](const std::optional<SequenceAudioEffect>& effect) {
        f.sequence({25,1}); auto sequence = f.draft.editSequences[0];
        if (effect) sequence.audioTracks[0].effects.append(*effect);
        if (effect && effect->kind == "limiter") {
            for (auto& clip : sequence.audioTracks[0].clips) clip.gainDb = 12;
            sequence.audioTracks = {sequence.audioTracks[0]};
        }
        f.draft.editSequences[0] = sequence;
        auto session = f.prepare(); auto cancelled = std::make_shared<std::atomic_bool>(false); SequenceMltAudioGraph graph;
        require(graph.prepare(session,cancelled,&f.error),f.error);
        QByteArray result; QList<QByteArray> frames;
        for (qint64 frame = 0; frame < graph.frameCount(); ++frame) {
            SequenceAudioBlock block; require(graph.readFrame(frame,&block,&f.error),f.error);
            result.append(block.pcm); frames.append(block.pcm);
        }
        if (effect) for (const auto frame : {qint64(0), qint64(1), graph.frameCount()/2, graph.frameCount()-1}) {
            SequenceAudioBlock revisited;
            require(graph.readFrame(frame,&revisited,&f.error),f.error);
            require(revisited.pcm == frames[static_cast<qsizetype>(frame)],
                effect->kind + QStringLiteral(" changed its PCM when a frame was revisited after a seek"));
        }
        require(graph.finish(&f.error),f.error);
        return result;
    };
    const auto dry = render({});
    double dryRms = 0.0;
    for (qsizetype i = 0; i + 4 <= dry.size(); i += 4) {
        const auto value = std::bit_cast<float>(qFromLittleEndian<quint32>(dry.constData() + i));
        dryRms += double(value) * double(value);
    }
    dryRms = std::sqrt(dryRms / std::max<qsizetype>(1, dry.size() / 4));
    double denoiseRms = 0.0;
    for (const auto& kind : {QStringLiteral("eqLow"),QStringLiteral("eqHigh"),QStringLiteral("compressor"),
            QStringLiteral("denoise"),QStringLiteral("reverb"),QStringLiteral("limiter")}) {
        auto effect = defaultSequenceAudioEffect(kind,id());
        if (kind == "eqLow" || kind == "eqHigh") effect.parameters["gainDb"] = 12;
        else if (kind == "compressor") { effect.parameters["thresholdDb"] = -36; effect.parameters["ratio"] = 8; }
        else if (kind == "denoise") effect.parameters["noiseFloorDb"] = -20;
        else if (kind == "reverb") { effect.parameters["inGain"] = 1; effect.parameters["outGain"] = .8; effect.parameters["delayMs"] = 20; effect.parameters["decay"] = .8; }
        else effect.parameters["limit"] = .1;
        const auto processed = render(effect);
        require(processed.size() == dry.size() && processed != dry,
            kind + QStringLiteral(" did not change the actual PCM or changed its duration"));
        if (kind == "limiter") {
            double peak = 0;
            for (qsizetype i = 0; i + 4 <= processed.size(); i += 4)
                peak = std::max(peak,std::abs(double(std::bit_cast<float>(qFromLittleEndian<quint32>(processed.constData()+i)))));
            require(peak <= .101,QStringLiteral("lookahead limiter peak %1 exceeded configured ceiling").arg(peak));
        }
        if (kind == "denoise") {
            for (qsizetype i = 0; i + 4 <= processed.size(); i += 4) {
                const auto value = std::bit_cast<float>(qFromLittleEndian<quint32>(processed.constData() + i));
                denoiseRms += double(value) * double(value);
            }
            denoiseRms = std::sqrt(denoiseRms / std::max<qsizetype>(1, processed.size() / 4));
        }
        std::cout << "PASS actual sequence PCM processor kind=" << kind.toStdString() << '\n';
    }
    require(denoiseRms < dryRms * .99,
        QStringLiteral("频谱降噪没有降低宽带噪声能量（干声 RMS=%1，处理后=%2）").arg(dryRms).arg(denoiseRms));
    auto disabled = defaultSequenceAudioEffect("eqLow",id()); disabled.enabled = false;
    require(render(disabled) == dry,"disabled EQ changed the original mix");
}
void limiterAlignment(Fixture& f)
{
    // Below the ceiling, a lookahead limiter must preserve every sample's
    // position, including the first/last frame and tracks with other delays.
    for (const FrameRate rate : {FrameRate{25,1}, FrameRate{30000,1001}}) {
        f.sequence(rate);
        auto& sequence = f.draft.editSequences[0];
        sequence.audioTracks.removeLast();
        for (auto& track : sequence.audioTracks) track.clips = {track.clips[0]};
        const auto render = [&]() {
            auto session = f.prepare();
            auto stop = std::make_shared<std::atomic_bool>(false); SequenceMltAudioGraph graph;
            require(graph.prepare(session, stop, &f.error), f.error);
            QByteArray pcm; QList<QByteArray> frames;
            for (qint64 frame = 0; frame < graph.frameCount(); ++frame) {
                SequenceAudioBlock block; require(graph.readFrame(frame, &block, &f.error), f.error);
                pcm.append(block.pcm); frames.append(block.pcm);
            }
            for (const qint64 frame : {graph.frameCount()-1, qint64(0), qint64(1)}) {
                SequenceAudioBlock block; require(graph.readFrame(frame, &block, &f.error), f.error);
                require(block.pcm == frames[qsizetype(frame)], "limiter alignment changed on seek");
            }
            require(graph.finish(&f.error), f.error); return pcm;
        };
        const auto dry = render();
        for (const double attack : {.1, 5.0, 80.0}) {
            auto limiter = defaultSequenceAudioEffect("limiter", id());
            limiter.parameters["limit"] = 1; limiter.parameters["attackMs"] = attack;
            sequence.audioTracks[0].effects = {limiter};
            limiter.id = id(); limiter.parameters["attackMs"] = 17.3;
            sequence.audioTracks[1].effects = {limiter};
            const auto limited = render();
            require(limited.size() == dry.size(), "limiter changed total samples");
            double worst = 0; qint64 firstMismatch = -1;
            for (qsizetype i = 0; i < dry.size(); i += 4) {
                const auto delta = std::abs(double(std::bit_cast<float>(qFromLittleEndian<quint32>(dry.constData()+i)))
                    - std::bit_cast<float>(qFromLittleEndian<quint32>(limited.constData()+i)));
                worst = std::max(worst, delta);
                if (delta > 2e-7 && firstMismatch < 0) firstMismatch = i / 8;
            }
            require(worst < 2e-7, QString("Limiter delayed below-ceiling signal: attack %1 ms, rate %2/%3, first mismatch %4, max error %5")
                .arg(attack).arg(rate.numerator).arg(rate.denominator).arg(firstMismatch).arg(worst));
        }
    }
    std::cout << "PASS limiter first/tail samples, mixed per-track delays, 0.1/5/80 ms attacks, fractional frame rate and seeks\n";
}
void spectralDenoiseQuality(const QString& worker)
{
    Fixture f(worker, false, true);
    f.sequence({25, 1});
    auto& sequence = f.draft.editSequences[0];
    sequence.audioTracks = {sequence.audioTracks[0]};
    sequence.audioTracks[0].clips = {sequence.audioTracks[0].clips[0]};
    sequence.audioTracks[0].clips[0].sourceOut = 48000;
    sequence.audioTracks[0].clips[0].gainDb = 0;
    const auto render = [&](bool denoise) {
        sequence.audioTracks[0].effects = denoise
            ? QList<SequenceAudioEffect>{defaultSequenceAudioEffect("denoise", id())}
            : QList<SequenceAudioEffect>{};
        auto snapshot = f.prepare();
        auto cancelled = std::make_shared<std::atomic_bool>(false); SequenceMltAudioGraph graph;
        require(graph.prepare(snapshot, cancelled, &f.error), f.error);
        QByteArray output; QList<QByteArray> frames;
        for (qint64 position = 0; position < graph.frameCount(); ++position) {
            SequenceAudioBlock block; require(graph.readFrame(position, &block, &f.error), f.error);
            output.append(block.pcm); frames.append(block.pcm);
        }
        for (const qint64 position : {qint64(0), qint64(1), graph.frameCount() / 2, graph.frameCount() - 1}) {
            SequenceAudioBlock revisit;
            require(graph.readFrame(position, &revisit, &f.error) && revisit.pcm == frames[static_cast<qsizetype>(position)],
                "spectral denoise changed PCM after random-access rebuild");
        }
        require(graph.finish(&f.error), f.error);
        sequence.audioTracks[0].effects.clear();
        return output;
    };
    const auto dry = render(false), processed = render(true);
    require(dry.size() == 48000 * 8 && processed.size() == dry.size(), "spectral denoise changed source duration");
    auto measure = [&](const QByteArray& pcm) {
        double signal = 0, noise = 0;
        for (qint64 sample = 0; sample < 48000; ++sample) {
            const auto actual = std::bit_cast<float>(qFromLittleEndian<quint32>(pcm.constData() + sample * 8));
            // The selected source begins at sample 17 while it is placed at
            // sequence sample 11, so the independent tone reference retains
            // that six-sample source phase offset.
            const auto target = .25 * std::sin(2.0 * 3.14159265358979323846 * 1000.0 * (sample + 6) / 48000.0);
            signal += target * actual; noise += (actual - target) * (actual - target);
        }
        const auto amplitude = 2.0 * signal / 48000.0;
        return std::pair{amplitude, std::sqrt(noise / 48000.0)};
    };
    const auto [dryTone, dryNoise] = measure(dry);
    const auto [processedTone, processedNoise] = measure(processed);
    require(processedNoise < dryNoise * .8 && processedTone > dryTone * .75,
        QStringLiteral("spectral denoise failed signal/noise quality bounds: tone %1→%2, residual %3→%4")
            .arg(dryTone).arg(processedTone).arg(dryNoise).arg(processedNoise));
    std::cout << "PASS spectral denoise retains a 1 kHz tone and reduces deterministic broadband noise; tone "
        << dryTone << "->" << processedTone << ", residual " << dryNoise << "->" << processedNoise << '\n';
}
void preparation(Fixture& f)
{
    f.sequence({25, 1}); SequencePreparationLimits limits; limits.maximumAudioBytes = 128;
    SequenceMediaSession failed;
    require(!failed.prepare(f.project, f.draft, f.draft.editSequences[0].versionId, f.worker, f.cancelled, &f.error, limits)
        && !failed.isPrepared() && !failed.plan() && failed.audioBytes() == 0, "failed cache budget published partial session");
    const qint64 cacheBytes = 88 + (f.probes[0].sampleCount + f.probes[1].sampleCount) * 8;
    qint64 originalBytes = 0;
    for (const auto& asset : f.draft.mediaAssets) originalBytes += asset.fileSize;
    limits.maximumAudioBytes = cacheBytes - 1;
    require(!failed.prepare(f.project, f.draft, f.draft.editSequences[0].versionId, f.worker, f.cancelled, &f.error, limits)
        && !failed.isPrepared(), "sum of individually valid audio caches escaped aggregate budget");
    limits.maximumAudioBytes = cacheBytes;
    limits.maximumTemporaryBytes = originalBytes + cacheBytes - 1;
    require(!failed.prepare(f.project, f.draft, f.draft.editSequences[0].versionId, f.worker, f.cancelled, &f.error, limits)
        && !failed.isPrepared(), "combined originals and audio escaped temporary budget");
    limits.maximumTemporaryBytes++;
    require(failed.prepare(f.project, f.draft, f.draft.editSequences[0].versionId, f.worker, f.cancelled, &f.error, limits)
        && failed.audioBytes() == cacheBytes, "exact aggregate budget rejected");
    for (const QString phase : {"sources", "probing", "audio", "verifying"}) {
        SequenceMediaSession stopped;
        require(!stopped.prepare(f.project, f.draft, f.draft.editSequences[0].versionId, f.worker, f.cancelled, &f.error, {},
            [&](const QString& current, int done, int) {
                if (current == phase && (current != "audio" || done == 1)) f.cancelled = true;
            }) && !stopped.isPrepared() && !stopped.plan() && stopped.audioBytes() == 0
            && stopped.decoded().sources.isEmpty() && !f.error.isEmpty(), "cancelled preparation published partial session");
        f.cancelled = false;
    }
    auto session = f.prepare();
    auto changed = f.draft; changed.editSequences[0].audioTracks[0].clips[0].gainDb++;
    require(!session->matchesContext(f.project, changed), "changed mix retained old media context");
    SequenceRenderSnapshot snapshot; require(makeSequenceRenderSnapshot(*session, &snapshot, &f.error), f.error);
    SequenceAudioReader reader(std::make_shared<const SequenceRenderSnapshot>(snapshot)); std::vector<StereoSample> previous{{1, 2}};
    require(!reader.readTrack(99, 0, 48, f.cancelled, &previous, &f.error) && previous[0] == StereoSample{1, 2}, "invalid track changed output");
    require(reader.readTrack(2, 0, 480, f.cancelled, &previous, &f.error)
        && std::all_of(previous.begin(), previous.end(), [](auto sample) { return sample == StereoSample{0, 0}; }), "muted track audible");
    require(!session->prepare(f.project, f.draft, f.draft.editSequences[0].versionId, f.worker, f.cancelled, &f.error), "live session rebound");
    std::cout << "PASS cumulative cache budgets, complete-session publication, context invalidation, arbitrary source coordinate reader and muted tracks\n";
}
void resampledDucking(Fixture& f)
{
    f.sequence({30000, 1001}); auto session = f.prepare(); SequenceRenderSnapshot snapshot;
    require(makeSequenceRenderSnapshot(*session, &snapshot, &f.error), f.error);
    constexpr qint64 shift = 451LL * 48000 + 7;
    auto music = snapshot.sequence.audioTracks[1].clips[0]; music.startSample = shift; music.gainDb = 0;
    music.soundCueId = id(); music.candidateId = id();
    auto voice = music; voice.id = id(); voice.soundCueId.clear(); voice.dialogueId = id(); voice.candidateId = id();
    voice.sourceIn = 37; voice.sourceOut = 4448; voice.startSample = shift + 6001;
    snapshot.sequence.audioTracks[0].clips = {voice}; snapshot.sequence.audioTracks[1].clips = {music};
    // 第三条静音轨仍引用另一原件，保持快照的完整来源集合。
    snapshot.duckedClipIds = {music.id};
    SequenceAudioReader reader(std::make_shared<const SequenceRenderSnapshot>(snapshot));
    const QList<qint64> points{5041, 5521, 6001, 10802, 10803, 11283, 11763, 5999};
    std::map<qint64, double> values;
    for (const auto point : points) {
        std::vector<StereoSample> output;
        require(reader.readTrack(1, shift + point, 1, f.cancelled, &output, &f.error), f.error);
        values.emplace(point, output[0][0]);
    }
    std::vector<StereoSample> contiguous;
    require(reader.readTrack(1, shift + 5041, 6723, f.cancelled, &contiguous, &f.error), f.error);
    for (const auto point : points) {
        require(std::abs(contiguous[static_cast<size_t>(point - 5041)][0] - values.at(point)) < 1e-12,
            QStringLiteral("sequence dialogue side-chain changed between one-sample and contiguous reads at %1").arg(point));
    }
    // The voice clip spans [6001,10803). The music is untouched before the
    // 20 ms lead-in and after the 20 ms release, while actual voice PCM
    // drives a smooth, deterministic attenuation in between.
    require(std::abs(values.at(5041) - .125) < .001 && std::abs(values.at(11763) - .125) < .001,
        QStringLiteral("dialogue priority did not return to unity outside the side-chain envelope: %1, %2")
            .arg(values.at(5041), 0, 'g', 17).arg(values.at(11763), 0, 'g', 17));
    require(values.at(5041) > values.at(5521) && values.at(5521) > values.at(6001),
        "dialogue priority did not ramp down from the actual voice level");
    require(values.at(6001) < .125 * .9 && values.at(10802) < .125 * .9,
        "dialogue priority did not attenuate music while dialogue PCM was present");
    require(values.at(10803) < values.at(11283) && values.at(11283) < values.at(11763),
        "dialogue priority did not ramp up after the half-open voice clip");
    require(std::abs(values.at(5999) - values.at(6001)) < .0002,
        "dialogue priority changed discontinuously at the voice clip boundary");
    require(values.at(6001) < values.at(5521) * .9,
        "level-linked side-chain did not differ materially from its lead-in level");
    const auto centerGain = [&](double gain, bool sameTrackBackground) {
        auto changed = snapshot;
        changed.sequence.audioTracks[0].clips[0].gainDb = gain;
        if (sameTrackBackground) {
            auto unrelated = voice; unrelated.id = id(); unrelated.dialogueId.clear();
            unrelated.soundCueId = id(); unrelated.gainDb = 12;
            changed.sequence.audioTracks[0].clips.append(unrelated);
        }
        SequenceAudioReader check(std::make_shared<const SequenceRenderSnapshot>(changed));
        std::vector<StereoSample> output;
        require(check.readTrack(1, shift + 8000, 1, f.cancelled, &output, &f.error), f.error);
        return output[0][0] / .125;
    };
    const auto weak = centerGain(-12, false), medium = centerGain(0, false), strong = centerGain(12, false);
    constexpr double gate = 0.015848931924611134;
    require(std::abs(medium - (1 - .75 * ((.125 - gate) / (.25 - gate)))) < .001
        && weak > medium && medium > strong && std::abs(strong - .25) < .001,
        QString("dialogue level cancelled in sidechain normalization: %1/%2/%3").arg(weak).arg(medium).arg(strong));
    require(std::abs(centerGain(0, true) - medium) < 1e-10,
        "background clip on dialogue track triggered dialogue sidechain");
    std::cout << "PASS actual 44.1k music/voice resampling, level-linked dialogue PCM ducking, 4411-source-sample trim, long non-millisecond placement, half-open envelope, and read-order invariance\n";
}
void dialogueBalance(Fixture& f)
{
    f.sequence({25, 1}); auto session = f.prepare(); SequenceRenderSnapshot snapshot;
    require(makeSequenceRenderSnapshot(*session, &snapshot, &f.error), f.error);
    auto voice = snapshot.sequence.audioTracks[1].clips[0];
    voice.id = id(); voice.startSample = 9600; voice.sourceIn = 0; voice.sourceOut = 35280;
    voice.gainDb = 0; voice.dialogueId = id(); voice.candidateId = id();
    auto music = voice; music.id = id(); music.dialogueId.clear(); music.soundCueId = id();
    snapshot.sequence.audioTracks[0].clips = {voice}; snapshot.sequence.audioTracks[1].clips = {music};
    const auto analyze = [&] {
        const auto result = analyzeSequenceDialogueBalance(snapshot, 0, 48000, f.cancelled);
        require(result.success, result.error); return result.report;
    };
    auto report = analyze(); auto findings = report["findings"].toList();
    require(findings.size() == 1 && findings[0].toMap()["firstSample"] == 9600
        && findings[0].toMap()["endSample"] == 48000
        && std::abs(findings[0].toMap()["marginDb"].toDouble()) < 1e-6,
        "dialogue masking risk failed independent equal-level/time reference");
    snapshot.sequence.audioTracks[1].clips[0].gainDb = -20;
    require(analyze()["findings"].toList().isEmpty(), "quiet background incorrectly masked voice");
    snapshot.sequence.audioTracks[1].clips[0].gainDb = 0;
    snapshot.sequence.audioTracks[0].muted = true;
    require(analyze()["findings"].toList().isEmpty(), "muted voice produced masking warning");
    snapshot.sequence.audioTracks[0].muted = false;
    snapshot.sequence.audioTracks[0].clips[0].gainDb = -60;
    require(analyze()["findings"].toList().isEmpty(), "inaudible voice produced masking warning");
    snapshot.sequence.audioTracks[0].clips[0].gainDb = 0;
    const auto shortRange = analyzeSequenceDialogueBalance(snapshot, 9600, 23999, f.cancelled);
    require(shortRange.success && shortRange.report["findings"].toList().isEmpty(), "short masking run accepted");
    // Roles are per clip: background in a dialogue track must not become
    // sidechain input or disappear from the level comparison.
    snapshot.sequence.audioTracks[0].clips.append(music);
    snapshot.sequence.audioTracks[1].clips.clear();
    require(analyze()["findings"].toList().size() == 1, "mixed-role track lost background risk");
    SequenceAudioReader reader(std::make_shared<const SequenceRenderSnapshot>(snapshot));
    std::vector<StereoSample> speech, bed, all;
    require(reader.readTrack(0, 14400, 4800, f.cancelled, &speech, &f.error, SequenceAudioReader::Role::Dialogue)
        && reader.readTrack(0, 14400, 4800, f.cancelled, &bed, &f.error, SequenceAudioReader::Role::Background)
        && reader.readTrack(0, 14400, 4800, f.cancelled, &all, &f.error), f.error);
    for (size_t i = 0; i < speech.size(); ++i)
        require(std::abs(speech[i][0] - .125) < 1e-6 && std::abs(bed[i][0] - .125) < 1e-6
            && std::abs(all[i][0] - .25) < 1e-6, "role separation included wrong clips");
    f.cancelled = true;
    const auto stopped = analyzeSequenceDialogueBalance(snapshot, 0, 48000, f.cancelled);
    f.cancelled = false;
    require(!stopped.success && stopped.report.isEmpty(), "cancel published partial masking report");
    std::cout << "PASS dialogue/background PCM risk, precise windows, mixed roles, quiet/muted voice and cancellation\n";
}
void finalVerification(Fixture& f)
{
    f.sequence({25, 1});
    auto session = f.prepare();
    const auto original = QDir(f.project.path).filePath(f.draft.mediaAssets[0].relativePath);
    const auto cached = session->audio(f.draft.mediaAssets[0].id, 0)->path();
    auto cancel = std::make_shared<std::atomic_bool>(false);
    for (const auto& path : {original, cached}) {
        SequenceMltAudioGraph graph;
        require(graph.prepare(session, cancel, &f.error), f.error);
        SequenceAudioBlock block;
        require(graph.readFrame(0, &block, &f.error), f.error);
        QFile file(path);
        require(file.open(QIODevice::ReadWrite) && file.seek(100), "open current source for same-size change");
        const auto saved = file.read(1); require(saved.size() == 1 && file.seek(100), "read source byte");
        const QByteArray changed(1, char(saved[0] ^ 1));
        require(file.write(changed) == 1 && file.flush(), "alter source byte"); file.close();
        require(!graph.finish(&f.error) && !f.error.isEmpty(), "changed source produced successful final receipt");
        SequenceMltAudioGraph rejected;
        require(!rejected.prepare(session, cancel, &f.error), "changed source accepted at preparation");
        require(file.open(QIODevice::ReadWrite) && file.seek(100) && file.write(saved) == 1 && file.flush(), "restore source byte"); file.close();
        require(!graph.finish(&f.error), "failed final verification silently recovered");
        SequenceMltAudioGraph retry;
        require(retry.prepare(session, cancel, &f.error) && retry.readFrame(0, &block, &f.error) && retry.finish(&f.error), f.error);
    }
    const auto privateSource = session->originalPath(f.draft.mediaAssets[0].id);
    session.reset();
    require(!QFile::exists(cached) && !QFile::exists(privateSource) && QFile::exists(original), "session cleanup removed original or leaked private cache");
    std::cout << "PASS final original/cache SHA verification, same-size changes, retry and private-cache cleanup\n";
}
void command(const QString& executable, const QStringList& arguments)
{
    QProcess process; process.start(executable, QStringList{"-hide_banner", "-v", "error", "-nostdin"} + arguments);
    require(process.waitForStarted(5000) && process.waitForFinished(30000) && process.exitStatus() == QProcess::NormalExit
        && process.exitCode() == 0, QString::fromUtf8(process.readAllStandardError()));
}
void compressed(Fixture& f, const QString& ffmpeg)
{
    const auto original = f.root.filePath("0.wav");
    QList<MediaAssetDraft> assets; QList<DecodedStreamProbe> probes; QList<QByteArray> references;
    for (const auto& extension : {QString("mp3"), QString("m4a"), QString("aac")}) {
        const auto source = f.root.filePath("compressed." + extension);
        command(ffmpeg, {"-i", original, "-c:a", extension == "mp3" ? "libmp3lame" : "aac", source});
        const auto reference = f.root.filePath(extension + ".f32");
        command(ffmpeg, {"-i", source, "-map", "0:a:0", "-c:a", "pcm_f32le", "-f", "f32le", reference});
        QFile file(reference); require(file.open(QIODevice::ReadOnly), "read independent compressed reference");
        references.append(file.readAll());
        MediaAssetDraft asset; require(storeShotMediaAsset(f.project.path, source, "audio", &asset, &f.error), f.error);
        DecodedStreamProbe probe;
        require(probeMediaInWorker(f.worker, {QDir(f.project.path).filePath(asset.relativePath), asset.sha256, asset.fileSize, 0},
            f.cancelled, &probe, &f.error), f.error);
        require(probe.sampleRate == 48000 && references.last().size() == probe.sampleCount * 8, "actual compressed samples differ from independent decoder");
        assets.append(asset); probes.append(probe); f.draft.mediaAssets.append(asset);
    }
    for (const FrameRate rate : {FrameRate{24000, 1001}, FrameRate{30000, 1001}, FrameRate{60000, 1001}}) {
        f.sequence(rate); auto& sequence = f.draft.editSequences[0]; sequence.audioTracks.clear();
        for (qsizetype index = 0; index < assets.size(); ++index) {
            SequenceAudioClip clip; clip.id = id(); clip.source = {assets[index].id, probes[index].sha256, probes[index].revisionId, 0};
            clip.sourceSampleCount = probes[index].sampleCount; clip.sourceIn = 17 + index * 7;
            clip.sourceOut = probes[index].sampleCount; clip.startSample = 11 + index * 9901; clip.gainDb = index ? -6 : 0;
            sequence.audioTracks.append({id(), "Compressed input", false, {clip}});
        }
        auto session = f.prepare(); SequenceMltAudioGraph graph;
        auto cancel = std::make_shared<std::atomic_bool>(false);
        require(graph.prepare(session, cancel, &f.error), f.error);
        std::vector<qint64> positions;
        for (qint64 i = 0; i < graph.frameCount(); ++i) positions.push_back(i);
        auto shuffled = positions; std::mt19937 random(5009); std::shuffle(shuffled.begin(), shuffled.end(), random);
        positions.insert(positions.end(), shuffled.begin(), shuffled.end()); double maximumError = 0;
        for (const auto position : positions) {
            SequenceAudioBlock block; require(graph.readFrame(position, &block, &f.error), f.error);
            for (qint64 i = 0; i < block.sampleCount; ++i) for (int channel = 0; channel < 2; ++channel) {
                double expectedValue = 0;
                for (qsizetype index = 0; index < assets.size(); ++index) {
                    const auto& clip = sequence.audioTracks[index].clips[0];
                    const auto offset = block.firstSample + i - clip.startSample + clip.sourceIn;
                    if (offset >= clip.sourceIn && offset < clip.sourceOut)
                        expectedValue += std::bit_cast<float>(qFromLittleEndian<quint32>(references[index].constData() + offset * 8 + channel * 4))
                            * std::pow(10.0, clip.gainDb / 20.0);
                }
                const float value = std::bit_cast<float>(qFromLittleEndian<quint32>(block.pcm.constData() + i * 8 + channel * 4));
                maximumError = std::max(maximumError, std::abs(value - expectedValue));
            }
        }
        require(maximumError < 2e-7 && graph.finish(&f.error), "compressed three-track mixture or final verification failed: " + f.error);
        std::cout << "PASS compressed MP3/M4A/ADTS MLT mixture rate=" << rate.numerator << '/' << rate.denominator
            << " frames=" << positions.size() << " max_error=" << maximumError << " including actual AAC padding and random reads\n";
    }
}
void rangeFile(Fixture& f)
{
    f.sequence({30000, 1001}); auto session = f.prepare();
    auto cancelled = std::make_shared<std::atomic_bool>(false);
    QString temporary;
    {
        SequenceMixFile file;
        require(file.prepare(session, 24018, 48122, cancelled, &f.error), f.error);
        temporary = file.path(); QFile input(temporary);
        require(input.open(QIODevice::ReadOnly), "open actual range file"); const auto bytes = input.readAll();
        require(file.firstSample() == 24018 && file.format().frameCount == 24104 && bytes.size() == 24104 * 4
            && file.conversion().clippedSamples == 0 && file.peak() > 0, "sample selection was quantized to video frames");
        for (qint64 i = 0; i < file.format().frameCount; ++i) for (int channel = 0; channel < 2; ++channel) {
            const auto actual = qFromLittleEndian<qint16>(bytes.constData() + i * 4 + channel * 2);
            require(std::abs(actual - std::clamp(std::lround(expected(i + 24018, channel) * 32768), -32768L, 32767L)) <= 1,
                "range file differs from independent device conversion");
        }
        require(!file.prepare(session, 0, 100, cancelled, &f.error) && file.path() == temporary && file.firstSample() == 24018,
            "existing preview overwritten on repeated prepare");
        require(file.verifySources(f.cancelled, &f.error), f.error);
    }
    require(!QFile::exists(temporary), "preview file leaked after destruction");
    SequenceMixFile retry;
    require(!retry.prepare(session, 0, 1000, cancelled, &f.error, 3999) && retry.path().isEmpty(), "output byte budget ignored");
    require(!retry.prepare(session, 0, 144001, cancelled, &f.error) && retry.path().isEmpty(), "out-of-sequence sample accepted");
    require(!retry.prepare(session, 0, 72017, cancelled, &f.error, 2LL * 1024 * 1024 * 1024,
        [&](qint64 done, qint64) { if (done > 0) *cancelled = true; }) && retry.path().isEmpty(), "cancelled range published partial file");
    *cancelled = false;
    require(retry.prepare(session, 48010, 48012, cancelled, &f.error) && retry.format().frameCount == 2, f.error);

    SequenceRenderSnapshot snapshot; require(makeSequenceRenderSnapshot(*session, &snapshot, &f.error), f.error);
    platform::MediaTemporaryDirectory conflict("sound-mix"); require(conflict.isValid(), "concurrent target directory");
    SequenceMixReceipt unchanged; unchanged.firstSample = -77;
    bool created = false;
    require(!writeSequenceMixPreview(snapshot, 29, 3000, conflict.filePath("preview.pcm"), cancelled, &unchanged, &f.error, 20000,
        [&](qint64 done, qint64) {
            if (done > 0 && !created) {
                QFile old(conflict.filePath("preview.pcm"));
                require(old.open(QIODevice::WriteOnly | QIODevice::NewOnly) && old.write("keep-concurrent", 15) == 15, "create concurrent target");
                created = true;
            }
        }) && created && unchanged.firstSample == -77 && !QFileInfo::exists(conflict.filePath("preview.pcm.part")),
        "target created during rendering overwritten or partial receipt published");
    QFile old(conflict.filePath("preview.pcm")); require(old.open(QIODevice::ReadOnly) && old.readAll() == "keep-concurrent", "concurrent target changed"); old.close();

    f.sequence({25, 1}); auto& sequence = f.draft.editSequences[0];
    auto loud = sequence.audioTracks[1].clips[0]; loud.id = id(); loud.sourceIn = 0; loud.sourceOut = 44100;
    loud.startSample = 0; loud.gainDb = 12;
    sequence.audioTracks.clear();
    for (int i = 0; i < 4; ++i) { loud.id = id(); sequence.audioTracks.append({id(), "Headroom", false, {loud}}); }
    auto loudSession = f.prepare(); SequenceMixFile loudFile;
    require(loudFile.prepare(loudSession, 17, 1017, cancelled, &f.error), f.error);
    require(loudFile.peak() > 1.9 && loudFile.conversion().clippedSamples == 2000, "MLT clipped headroom before device conversion or counted outside selected range");
    std::cout << "PASS sample-exact preview files, output budget/cancel/retry, private cleanup, float headroom and selected-range clipping report\n";
}
void losslessCuts(const QString& worker)
{
    // 非恒定 44.1 kHz 原件用于发现切点处重采样相位或滤波边缘被重新计算。
    Fixture f(worker, true); f.sequence({30000, 1001});
    auto session = f.prepare(); SequenceRenderSnapshot original;
    require(makeSequenceRenderSnapshot(*session, &original, &f.error), f.error);
    const auto clipId = original.sequence.audioTracks[1].clips[0].id;
    SequenceCutPlan first, second, joined;
    require(planSequenceCut(original.sequence, {"split", clipId, {}, 1124}, &first, &f.error), f.error);
    const auto tailId = first.sequence.audioTracks[1].clips[1].id;
    require(planSequenceCut(first.sequence, {"split", tailId, {}, 9187}, &second, &f.error), f.error);
    auto divided = original; divided.sequence = second.sequence;
    auto cancelled = std::make_shared<std::atomic_bool>(false);
    SequenceMltAudioGraph before, after;
    require(before.prepare(original, cancelled, &f.error) && after.prepare(divided, cancelled, &f.error), f.error);
    require(before.frameCount() == after.frameCount() && before.contentSamples() == after.contentSamples(), "audio cut changed duration");
    for (qint64 frame = before.frameCount() - 1; frame >= 0; --frame) {
        SequenceAudioBlock a, b;
        require(before.readFrame(frame, &a, &f.error) && after.readFrame(frame, &b, &f.error), f.error);
        require(a.firstSample == b.firstSample && a.sampleCount == b.sampleCount && a.pcm == b.pcm,
            "44.1k cut changed actual mixed PCM at frame " + QString::number(frame));
    }
    require(before.finish(&f.error) && after.finish(&f.error), f.error);
    require(planSequenceCut(second.sequence, {"merge", tailId, second.sequence.audioTracks[1].clips[2].id, 0}, &joined, &f.error), f.error);
    require(planSequenceCut(joined.sequence, {"merge", clipId, tailId, 0}, &first, &f.error), f.error);
    require(sequenceAudioSampleCount(first.sequence.audioTracks[1].clips[0])
        == sequenceAudioSampleCount(original.sequence.audioTracks[1].clips[0]), "merge changed resampled extent");
    // 移到新位置后仍读取原选区，不能从原生入点重新开始。
    auto moved = original; moved.sequence.audioTracks[1].clips = {second.sequence.audioTracks[1].clips[1]};
    moved.sequence.audioTracks[1].clips[0].startSample = 0;
    SequenceAudioReader source(std::make_shared<const SequenceRenderSnapshot>(original));
    SequenceAudioReader shifted(std::make_shared<const SequenceRenderSnapshot>(moved));
    std::vector<StereoSample> a, b;
    require(source.readTrack(1, 1124, 8063, f.cancelled, &a, &f.error)
        && shifted.readTrack(1, 0, 8063, f.cancelled, &b, &f.error) && a == b,
        "moving a split window changed its actual samples: " + f.error);
    std::cout << "PASS patterned 44.1k split at non-frame samples, byte-identical actual mix, reverse reads, join and moved window\n";
}
void assembledSamples(const QString& worker)
{
    Fixture f(worker, true); f.sequence({30000, 1001});
    auto& sequence = f.draft.editSequences[0];
    auto target = sequence.audioTracks[1].clips[0]; target.gainDb = -6; target.sourceOut = target.sourceIn + 22050;
    auto donor = target; donor.id = id(); donor.sourceIn = 137; donor.sourceOut = 44237; donor.startSample = 0; donor.gainDb = -12;
    sequence.audioTracks = {{id(), "目标", false, {target}}, {id(), "来源", true, {donor}}};
    const auto session = f.prepare(); SequenceRenderSnapshot original;
    require(makeSequenceRenderSnapshot(*session, &original, &f.error), f.error);
    const qint64 oldEnd = target.startSample + sequenceAudioSampleCount(target);
    const auto donorLength = sequenceAudioSampleCount(donor);
    auto reference = original; reference.sequence.audioTracks[1].muted = false;
    SequenceAudioReader reader(std::make_shared<const SequenceRenderSnapshot>(reference));
    std::vector<StereoSample> oldSamples, donorSamples;
    require(reader.readTrack(0, 0, oldEnd, f.cancelled, &oldSamples, &f.error)
        && reader.readTrack(1, 0, donorLength, f.cancelled, &donorSamples, &f.error), f.error);
    auto cancelled = std::make_shared<std::atomic_bool>(false);
    for (const auto* operation : {"copy", "insert", "overwrite", "replace"}) {
        SequenceAssemblyRequest request{operation, donor.id, sequence.audioTracks[0].id, {}, 1001, 2003, 1124, false, {}};
        if (request.operation == "replace") { request.targetId = target.id; request.position = 0; }
        SequenceAssemblyPlan plan; require(planSequenceAssembly(original.sequence, request, &plan, &f.error), f.error);
        auto snapshot = original; snapshot.sequence = plan.sequence; SequenceMltAudioGraph graph;
        require(graph.prepare(snapshot, cancelled, &f.error), f.error);
        const qint64 position = request.operation == "replace" ? target.startSample : request.position;
        const qint64 end = request.operation == "insert" ? oldEnd + request.length : request.operation == "replace" ? position + request.length : oldEnd;
        // 用原混音结果逐采样构造预期，能发现 44.1→48 kHz 滤波在切点处重新开始的问题。
        for (qint64 frame = FrameTime(sequence.frameRate).frameAtSample(end - 1, 48000); frame >= 0; --frame) {
            SequenceAudioBlock block; require(graph.readFrame(frame, &block, &f.error), f.error);
            for (qint64 index = 0; index < block.sampleCount; ++index) {
                const auto sample = block.firstSample + index;
                StereoSample expected{};
                if (request.operation != "replace") {
                    const bool inside = sample >= position && sample < position + request.length;
                    const auto oldSample = request.operation == "insert" && sample >= position + request.length ? sample - request.length : sample;
                    if (oldSample < oldEnd && (!inside || request.operation == "copy")) expected = oldSamples[oldSample];
                }
                if (sample >= position && sample < position + request.length) {
                    const auto& value = donorSamples[1001 + sample - position];
                    expected[0] += value[0]; expected[1] += value[1];
                }
                const auto* pcm = block.pcm.constData() + index * 8;
                require(std::abs(std::bit_cast<float>(qFromLittleEndian<quint32>(pcm)) - expected[0]) < 2e-7
                    && std::abs(std::bit_cast<float>(qFromLittleEndian<quint32>(pcm + 4)) - expected[1]) < 2e-7,
                    "assembled PCM differs: " + request.operation + " sample=" + QString::number(sample));
            }
        }
        require(graph.finish(&f.error), f.error);
    }
    std::cout << "PASS patterned 44.1k copy/insert/overwrite/replace, sample-exact source phase and overlapping mix via actual MLT output\n";
}
void fineEditedSamples(const QString& worker)
{
    Fixture f(worker, true); f.sequence({30000, 1001});
    auto& sequence = f.draft.editSequences[0]; auto source = sequence.audioTracks[1].clips[0];
    source.sourceIn = 0; source.sourceOut = source.sourceSampleCount; source.startSample = 0;
    sequence.audioTracks = {{id(), "完整原件", false, {source}}};
    const auto session = f.prepare(); SequenceRenderSnapshot reference;
    require(makeSequenceRenderSnapshot(*session, &reference, &f.error), f.error);
    SequenceAudioReader full(std::make_shared<const SequenceRenderSnapshot>(reference));
    std::vector<StereoSample> fullSamples;
    require(full.readTrack(0, 0, 12000, f.cancelled, &fullSamples, &f.error), f.error);
    auto original = reference; original.sequence.audioTracks[0].clips.clear();
    for (int index = 0; index < 3; ++index) {
        auto clip = source; clip.id = id(); clip.sourceIn = 1470 + index * 2940;
        clip.sourceOut = clip.sourceIn + 1470; clip.startSample = index * 1600;
        original.sequence.audioTracks[0].clips.append(clip);
    }
    SequenceAudioReader before(std::make_shared<const SequenceRenderSnapshot>(original));
    std::vector<StereoSample> oldSamples;
    require(before.readTrack(0, 0, 4800, f.cancelled, &oldSamples, &f.error), f.error);
    auto cancelled = std::make_shared<std::atomic_bool>(false);
    struct Scenario { QString operation, edge; qint64 delta, end; };
    for (const auto& item : QList<Scenario>{{"roll", "out", 317, 4800}, {"slip", {}, -1001, 4800},
            {"slide", {}, 173, 4800}, {"ripple-trim", "in", -173, 4973}}) {
        SequenceFineEditPlan plan;
        require(planSequenceFineEdit(original.sequence, {item.operation, original.sequence.audioTracks[0].clips[1].id, item.edge, item.delta, {}}, &plan, &f.error), f.error);
        auto edited = original; edited.sequence = plan.sequence; SequenceMltAudioGraph graph;
        require(graph.prepare(edited, cancelled, &f.error) && graph.contentSamples() == item.end, f.error);
        // 147 个 44.1 kHz 样本对应 160 个输出采样，利用整周期锚点构造独立的完整原件参照。
        for (qint64 frame = graph.frameCount() - 1; frame >= 0; --frame) {
            SequenceAudioBlock block; require(graph.readFrame(frame, &block, &f.error), f.error);
            for (qint64 index = 0; index < block.sampleCount; ++index) {
                const auto sample = block.firstSample + index; StereoSample expected{};
                if (sample < item.end) {
                    if (item.operation == "roll") expected = sample >= 1600 && sample < 3517 ? fullSamples[4800 + sample - 1600] : oldSamples[sample];
                    else if (item.operation == "slip") expected = sample >= 1600 && sample < 3200 ? fullSamples[3799 + sample - 1600] : oldSamples[sample];
                    else if (item.operation == "slide") expected = sample < 1773 ? fullSamples[1600 + sample]
                        : sample < 3373 ? oldSamples[1600 + sample - 1773] : oldSamples[sample];
                    else expected = sample < 1600 ? oldSamples[sample] : sample < 3373 ? fullSamples[4627 + sample - 1600] : oldSamples[sample - 173];
                }
                for (int channel = 0; channel < 2; ++channel) {
                    const auto actual = std::bit_cast<float>(qFromLittleEndian<quint32>(block.pcm.constData() + index * 8 + channel * 4));
                    require(std::abs(actual - expected[channel]) < 2e-7,
                        "fine edit actual source PCM differs: " + item.operation + " sample=" + QString::number(sample));
                }
            }
        }
        require(graph.finish(&f.error), f.error);
    }
    auto baseline = original.sequence; baseline.audioTracks[0].clips = {baseline.audioTracks[0].clips[1]};
    auto anchor = baseline.audioTracks[0].clips[0]; anchor.id = id();
    baseline.audioTracks.append({id(), "静音参照", true, {anchor}});
    SequenceSyncPlan sync; SequenceFineEditPlan slip;
    require(planSequenceSynchronization(baseline, {"create", {}, "声音同步", anchor.id, {baseline.audioTracks[0].clips[0].id, anchor.id}}, &sync, &f.error), f.error);
    require(planSequenceFineEdit(sync.sequence, {"slip", baseline.audioTracks[0].clips[0].id, {}, 37, {}}, &slip, &f.error), f.error);
    require(planSequenceSynchronization(slip.sequence, {"resync", sync.sequence.syncGroups[0].id, {}, anchor.id, {}}, &sync, &f.error), f.error);
    require(sync.sequence.audioTracks[0].clips[0].startSample == 1637, "resync failed to restore sample origin");
    auto synchronized = original; synchronized.sequence = sync.sequence; SequenceMltAudioGraph graph;
    synchronized.sequence.productionRecords = {{id(), synchronized.sequence.episodeId, "scene", id(), "原场次", "needs_shot", "补拍说明", QString(64, 'b'), {}}};
    require(graph.prepare(synchronized, cancelled, &f.error), f.error);
    for (qint64 frame = 0; frame < graph.frameCount(); ++frame) {
        SequenceAudioBlock block; require(graph.readFrame(frame, &block, &f.error), f.error);
        for (qint64 i = 0; i < block.sampleCount; ++i) for (int channel = 0; channel < 2; ++channel) {
            const auto sample = block.firstSample + i;
            const double expected = sample >= 1637 && sample < 3237 ? fullSamples[4800 + sample - 1600][channel] : 0;
            const auto actual = std::bit_cast<float>(qFromLittleEndian<quint32>(block.pcm.constData() + i * 8 + channel * 4));
            require(std::abs(actual - expected) < 2e-7, "resync changed original 44.1 kHz source phase or emitted wrong sample");
        }
    }
    require(graph.finish(&f.error), f.error);
    std::cout << "PASS roll/slip/slide/ripple and resync real 44.1k source handles, source phase and actual MLT PCM\n";
}
void mono(Fixture& f)
{
    f.sequence({30000, 1001}); f.draft.editSequences[0].channels = 1;
    auto session = f.prepare(); auto cancelled = std::make_shared<std::atomic_bool>(false);
    SequenceMltAudioGraph graph; require(graph.prepare(session, cancelled, &f.error), f.error);
    double maximumError = 0;
    for (qint64 position = graph.frameCount() - 1; position >= 0; --position) {
        SequenceAudioBlock block; require(graph.readFrame(position, &block, &f.error), f.error);
        require(block.pcm.size() == block.sampleCount * 4, "mono float block still interleaves stereo");
        for (qint64 i = 0; i < block.sampleCount; ++i) {
            const auto value = std::bit_cast<float>(qFromLittleEndian<quint32>(block.pcm.constData() + i * 4));
            const auto oracle = (expected(block.firstSample + i, 0) + expected(block.firstSample + i, 1)) / 2;
            maximumError = std::max(maximumError, std::abs(value - oracle));
        }
    }
    require(maximumError < 2e-7 && graph.finish(&f.error), "mono float samples differ from independent reference: " + f.error);
    SequenceMixFile file;
    require(!file.prepare(session, 24018, 48122, cancelled, &f.error, 48207) && file.path().isEmpty(), "mono budget ignored");
    require(file.prepare(session, 24018, 48122, cancelled, &f.error, 48208), f.error);
    QFile input(file.path()); require(input.open(QIODevice::ReadOnly), "open mono range"); const auto bytes = input.readAll();
    require(file.format().channels == 1 && file.format().frameBytes == 2 && file.format().frameCount == 24104
        && bytes.size() == 48208, "mono file length or device format wrong");
    for (qint64 i = 0; i < 24104; ++i) {
        const auto oracle = (expected(24018 + i, 0) + expected(24018 + i, 1)) * 16384;
        require(std::abs(qFromLittleEndian<qint16>(bytes.constData() + i * 2) - std::lround(oracle)) <= 1,
            "mono selected PCM differs from independent original-channel average");
    }
    std::cout << "PASS mono reversed frame reads, independent float samples, selected PCM, exact byte budget and device format; max_error=" << maximumError << '\n';
}
}
int main(int argc, char** argv)
{
    QCoreApplication application(argc, argv);
    try {
        require(application.arguments().size() == 3, "worker and independent FFmpeg paths required");
        std::unique_ptr<Mlt::Repository> repository(Mlt::Factory::init(std::getenv("MLT_REPOSITORY")));
        require(repository != nullptr, "MLT factory unavailable");
        Fixture fixture(application.arguments()[1]); limiterAlignment(fixture); dialogueBalance(fixture); preparation(fixture);
        render(fixture, {24000, 1001}, 0); render(fixture, {30000, 1001}, 0); render(fixture, {60000, 1001}, 451LL * 48000 + 7);
        resampledDucking(fixture); finalVerification(fixture); compressed(fixture, application.arguments()[2]); rangeFile(fixture);
        mono(fixture); losslessCuts(application.arguments()[1]); assembledSamples(application.arguments()[1]); fineEditedSamples(application.arguments()[1]);
        automationResample(fixture); actualTrackProcessors(fixture); spectralDenoiseQuality(application.arguments()[1]);
        return 0;
    } catch (const std::exception& exception) { std::cerr << exception.what() << '\n'; return 1; }
}
