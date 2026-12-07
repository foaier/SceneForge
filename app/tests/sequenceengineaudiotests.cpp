#include "../src/media/sequencemltaudiograph.h"
#include "../src/media/sequencemixfile.h"
#include "../src/media/sequencemixrender.h"
#include "../src/project/shotmediaasset.h"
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
void wave(const QString& path, int rate, bool constant)
{
    const qint64 samples = 3LL * rate; QByteArray bytes(44 + samples * 4, '\0');
    bytes.replace(0, 4, "RIFF"); qToLittleEndian<quint32>(bytes.size() - 8, bytes.data() + 4); bytes.replace(8, 8, "WAVEfmt ");
    qToLittleEndian<quint32>(16, bytes.data() + 16); qToLittleEndian<quint16>(1, bytes.data() + 20);
    qToLittleEndian<quint16>(2, bytes.data() + 22); qToLittleEndian<quint32>(rate, bytes.data() + 24);
    qToLittleEndian<quint32>(rate * 4, bytes.data() + 28); qToLittleEndian<quint16>(4, bytes.data() + 32);
    qToLittleEndian<quint16>(16, bytes.data() + 34); bytes.replace(36, 4, "data"); qToLittleEndian<quint32>(samples * 4, bytes.data() + 40);
    for (qint64 i = 0; i < samples; ++i) for (int c = 0; c < 2; ++c)
        qToLittleEndian<qint16>(constant ? qint16(4096) : pattern(i, c), bytes.data() + 44 + i * 4 + c * 2);
    QFile file(path); require(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(), "write wave fixture");
}
struct Fixture {
    QTemporaryDir root;
    ProjectInfo project;
    ProjectDraft draft;
    QString worker, error;
    QList<DecodedStreamProbe> probes;
    std::atomic_bool cancelled{false};
    explicit Fixture(QString path) : worker(std::move(path))
    {
        project.id = id(); project.path = root.path();
        EpisodeDraft episode; episode.id = id(); draft.episodes.append(episode);
        for (int n = 0; n < 2; ++n) {
            const auto source = root.filePath(QString::number(n) + ".wav"); wave(source, n ? 44100 : 48000, n == 1);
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
    for (const auto& point : QList<QPair<qint64, double>>{{5041, 1.0}, {5521, .625}, {6001, .25},
             {10802, .25}, {10803, .25}, {11283, .625}, {11763, 1.0}, {5999, .2515625}}) {
        std::vector<StereoSample> output;
        require(reader.readTrack(1, shift + point.first, 1, f.cancelled, &output, &f.error), f.error);
        for (int channel = 0; channel < 2; ++channel)
            require(std::abs(output[0][channel] - .125 * point.second) < 1e-6, "44.1k source trim or long absolute duck boundary rounded incorrectly");
    }
    std::cout << "PASS actual 44.1k music/voice resampling, 4411-source-sample trim, long non-millisecond placement and half-open duck envelope\n";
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
}
int main(int argc, char** argv)
{
    QCoreApplication application(argc, argv);
    try {
        require(application.arguments().size() == 3, "worker and independent FFmpeg paths required");
        std::unique_ptr<Mlt::Repository> repository(Mlt::Factory::init(std::getenv("MLT_REPOSITORY")));
        require(repository != nullptr, "MLT factory unavailable");
        Fixture fixture(application.arguments()[1]); preparation(fixture);
        render(fixture, {24000, 1001}, 0); render(fixture, {30000, 1001}, 0); render(fixture, {60000, 1001}, 451LL * 48000 + 7);
        resampledDucking(fixture); finalVerification(fixture); compressed(fixture, application.arguments()[2]); rangeFile(fixture);
        return 0;
    } catch (const std::exception& exception) { std::cerr << exception.what() << '\n'; return 1; }
}
