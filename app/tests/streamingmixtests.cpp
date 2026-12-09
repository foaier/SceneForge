#include "../src/media/pcmmixrenderer.h"
#include "../src/media/soundmixfile.h"
#include "../src/media/soundaudiocontroller.h"
#include "../src/platform/pcmaudiostream.h"
#include "../src/project/projectcontroller.h"
#include "wavefixture.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileInfo>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>
#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace sceneforge;
namespace {
void require(bool ok, const QString& message) { if (!ok) throw std::runtime_error(message.toStdString()); }
void waitFor(const std::function<bool()>& ready)
{
    QElapsedTimer deadline; deadline.start();
    while (!ready() && deadline.elapsed() < 45000) { QEventLoop loop; QTimer::singleShot(5, &loop, &QEventLoop::quit); loop.exec(); }
    require(ready(), "async deadline");
}
QString id(const QVariantList& values) { return values.first().toMap().value("id").toString(); }
media::PcmMixSource wave(int rate, qint64* largestRead)
{
    media::PcmMixSource source;
    source.format = {1, rate, 16, 2, rate, 44, rate * 2}; source.sourceFrames = rate;
    source.readFrames = [rate, largestRead](qint64 begin, qint64 end, QString*) {
        require(begin >= 0 && end > begin && end <= rate, "source range escaped");
        *largestRead = std::max(*largestRead, (end - begin) * 2);
        QByteArray bytes((end - begin) * 2, Qt::Uninitialized);
        for (auto i = begin; i < end; ++i) qToLittleEndian<qint16>(qint16((i * 37) % 12000 - 6000), bytes.data() + (i - begin) * 2);
        return bytes;
    };
    return source;
}
void kernel()
{
    std::atomic_bool cancelled{false}; qint64 largestRead = 0;
    auto music = wave(44100, &largestRead); music.startMilliseconds = 17; music.duckForDialogue = true;
    auto voice = wave(16000, &largestRead); voice.dialogue = true; voice.startMilliseconds = 103; voice.sourceFrames = 8000;
    QList<media::PcmMixSource> sources{music, voice}; QString error;
    const auto total = media::pcmMixDurationFrames(sources, &error); require(total > 0, error);
    QByteArray expected, chunked, range;
    auto sink = [](QByteArray& destination) { return [&destination](const QByteArray& bytes, QString*) { destination += bytes; return true; }; };
    auto full = media::renderPcmMixBlocks(sources, 0, total, sink(expected), cancelled, .25, 20, 4800);
    auto split = media::renderPcmMixBlocks(sources, 0, total, sink(chunked), cancelled, .25, 20, 137);
    require(full.success && split.success && expected == chunked && full.clippedSampleCount == split.clippedSampleCount
        && full.overlapFrameCount == split.overlapFrameCount && full.rmsAfterClamp == split.rmsAfterClamp, "block size changed phase, gain or statistics");
    const qint64 begin = 4101, end = 31419;
    auto partial = media::renderPcmMixBlocks(sources, begin, end, sink(range), cancelled, .25, 20, 997);
    require(partial.success && range == expected.mid(begin * 4, (end - begin) * 4), "selected range reset resampling or duck ramp");
    double energy = 0;
    for (qsizetype offset = 0; offset < range.size(); offset += 2) {
        const double value = qFromLittleEndian<qint16>(range.constData() + offset) / 32768.0; energy += value * value;
    }
    require(std::abs(std::sqrt(energy / (range.size() / 2)) - partial.rmsAfterClamp) < 1e-12
        && largestRead <= 2 * (4800 + 2 * media::PcmResampler::radius + 2), "range RMS or bounded read incorrect");
    QByteArray adaptiveBytes;
    const auto adaptive = media::renderPcmMixBlocks(sources, 0, total, sink(adaptiveBytes), cancelled,
        .25, 20, 137, true);
    require(adaptive.success && adaptive.adaptiveDialoguePriority && adaptive.dialoguePriorityFrames > 0
        && adaptive.dialoguePeak > 0 && adaptiveBytes != expected,
        "level-linked dialogue priority did not inspect dialogue PCM or change the side-chain mix");
    QByteArray adaptiveSplit;
    const auto adaptiveChunked = media::renderPcmMixBlocks(sources, 0, total, sink(adaptiveSplit), cancelled,
        .25, 20, 4800, true);
    require(adaptiveChunked.success && adaptiveSplit == adaptiveBytes,
        "level-linked dialogue priority changed with block size");
    // 非整比例采样的独立期望值，覆盖块边界前后而不是只比较两次相同实现。
    auto plain = music; plain.duckForDialogue = false; QByteArray raw;
    plain.readFrames = [](qint64 begin, qint64 end, QString*) {
        QByteArray bytes((end - begin) * 2, Qt::Uninitialized);
        for (auto i = begin; i < end; ++i)
            qToLittleEndian<qint16>(qint16(std::lround(8192 * std::sin(2 * 3.14159265358979323846 * 1000 * i / 44100))), bytes.data() + (i - begin) * 2);
        return bytes;
    };
    const qint64 first = 1901, last = 2901;
    require(media::renderPcmMixBlocks({plain}, first, last, sink(raw), cancelled, .25, 20, 31).success, "analytic range failed");
    for (qint64 frame = first; frame < last; ++frame) {
        const auto expectedSample = std::llround(8192 * std::sin(2 * 3.14159265358979323846 * 1000 * (frame - plain.startMilliseconds * 48) / 48000));
        require(std::abs(qFromLittleEndian<qint16>(raw.constData() + (frame - first) * 4) - expectedSample) <= 1, "analytic band-limited sine mismatch");
    }
    auto broken = music; broken.readFrames = [](qint64, qint64, QString*) { return QByteArray(1, '\0'); };
    require(!media::renderPcmMixBlocks({broken}, 0, 48000, sink(raw), cancelled).success, "short read accepted");
    require(!media::renderPcmMixBlocks(sources, 0, total, [](const QByteArray&, QString*) { return false; }, cancelled).success, "failed sink accepted");
    int blocks = 0;
    auto stopped = media::renderPcmMixBlocks(sources, 0, total, [&](const QByteArray&, QString*) { if (++blocks == 3) cancelled.store(true); return true; }, cancelled);
    require(stopped.cancelled && !stopped.success, "render cancellation reported success"); cancelled.store(false);
    auto late = music; late.startMilliseconds = 20000000;
    require(!media::renderPcmMixBlocks({late}, 0, late.startMilliseconds * 48 + 48000, sink(raw), cancelled).success, "output bound ignored");
    raw.clear(); require(media::renderPcmMixBlocks({late}, late.startMilliseconds * 48 + 1, late.startMilliseconds * 48 + 9, sink(raw), cancelled).success
        && raw.size() == 32, "late range required entire prefix render");
    std::cout << "PASS block invariance, analytic fractional phase, selected-range ducking/RMS, bounded reads, sink failure and cancellation\n";
}
void fileAndController(const QString& root)
{
    const auto source = QDir(root).filePath("long-recording.wav"); require(writeSilentWave(source, 1100000), "long fixture");
    project::ProjectController c; media::SoundAudioController audio(&c);
    require(c.setLibraryRoot(QDir(root).filePath("library")) && c.createProject("Streaming mix", {}, "series"), c.errorMessage());
    require(c.saveSoundCue(c.soundCueSnapshot(), {{"title", "Long music"}, {"category", "music"}}), c.errorMessage()); const auto cue = id(c.soundCues());
    require(audio.importRecording(cue, QUrl::fromLocalFile(source), "Owned recording", "Original silence", "authorized", "Self created"), audio.message());
    waitFor([&] { return !audio.busy(); }); require(audio.status() == "completed", audio.message());
    const auto clip = id(c.soundCueSnapshot(cue).value("candidates").toList());
    require(c.editSoundCandidate(c.soundCueSnapshot(cue), clip, {{"status", "accepted"}}), c.errorMessage());
    auto plan = c.soundMixSnapshot("中文"); require(plan.value("ready").toBool() && plan.value("durationFrames").toLongLong() == 52800000, "long input/output still rejected");
    const auto baseline = c.soundCueSnapshot(cue); std::atomic_bool cancelled{false}; QString path;
    const auto asset = plan.value("sources").toList().first().toMap().value("asset").toMap();
    const auto original = QDir(c.currentProjectPath()).filePath(asset.value("relativePath").toString());
    {
        media::SoundMixFile rendered;
        require(rendered.prepare(c.currentProjectPath(), plan, 0, 200LL * 48000, cancelled), rendered.analysis().error);
        path = rendered.path(); const auto analysis = rendered.analysis();
        require(analysis.success && analysis.pcm.isEmpty() && analysis.format.dataBytes == 38400000 && analysis.silentOutput
            && QFileInfo(path).size() == analysis.format.dataBytes, "long mix did not render into bounded file");
        QFile input(path); require(input.open(QIODevice::ReadOnly) && input.read(100) == QByteArray(100, '\0')
            && input.seek(analysis.format.dataBytes - 100) && input.read(100) == QByteArray(100, '\0'), "rendered silence bytes wrong"); input.close();
        QFile changed(original); require(changed.open(QIODevice::ReadWrite) && changed.seek(44) && changed.write("x", 1) == 1 && changed.flush(), "tamper fixture");
        QString error; require(!rendered.verifySources(cancelled, &error), "source change after render ignored");
        require(changed.seek(44) && changed.write("\0", 1) == 1 && changed.flush(), "restore fixture"); changed.close();
        require(rendered.verifySources(cancelled, &error), error);
    }
    require(!QFileInfo::exists(path), "temporary mix not removed");
    {
        media::SoundMixFile interrupted;
        require(!interrupted.prepare(c.currentProjectPath(), plan, 0, 48000, cancelled, [&] { cancelled.store(true); })
            && interrupted.path().isEmpty(), "cancelled prepare exposed output"); cancelled.store(false);
    }
    require(audio.previewMix(plan, 1099.5, 1099.7), audio.message()); waitFor([&] { return !audio.busy(); });
    require(audio.status() == "completed" && audio.mixReport().value("playbackCompleted").toBool()
        && audio.mixReport().value("rangeStartMilliseconds").toDouble() == 1099500
        && audio.mixReport().value("durationMilliseconds").toLongLong() == 200, "late range playback failed: " + audio.message());
    require(!audio.previewMix(plan, 1, 0) && audio.mixReport().isEmpty() && !audio.previewMix(plan, 0, 1101), "invalid range accepted or old report retained");
    require(audio.previewMix(plan, 0, 200), audio.message()); waitFor([&] { return audio.status() == "playing" || !audio.busy(); });
    require(audio.status() == "playing" && c.audioIoBusy() && !c.closeProject() && !audio.mixReport().value("playbackCompleted").toBool(), "stream state or IO guard lost");
    audio.cancel(); waitFor([&] { return !audio.busy(); });
    require(audio.status() == "cancelled" && !c.audioIoBusy() && !audio.mixReport().value("playbackCompleted").toBool()
        && c.soundCueSnapshot(cue) == baseline, "cancel changed originals/candidates or falsely completed playback");
    const auto episode = c.currentEpisodeId(); require(c.createEpisode("Other"), c.errorMessage()); const auto other = c.currentEpisodeId();
    require(c.selectEpisode(episode) && audio.previewMix(plan, 0, 2), audio.message());
    waitFor([&] { return audio.status() == "playing" || !audio.busy(); }); require(c.selectEpisode(other), c.errorMessage());
    waitFor([&] { return !audio.busy(); }); require(audio.status() == "cancelled" && audio.mixReport().isEmpty(), "old episode mix report survived");
    require(c.selectEpisode(episode) && audio.previewMix(plan, 0, 2), audio.message());
    waitFor([&] { return audio.status() == "playing" || !audio.busy(); });
    QFile altered(original); require(altered.open(QIODevice::ReadWrite) && altered.seek(44) && altered.write("x", 1) == 1 && altered.flush(), "in-play tamper"); altered.close();
    waitFor([&] { return !audio.busy(); }); require(audio.status() == "failed" && audio.mixReport().isEmpty(), "end verification ignored tampering");
    QFile restore(original); require(restore.open(QIODevice::ReadWrite) && restore.seek(44) && restore.write("\0", 1) == 1, "restore original"); restore.close();
    std::cout << "PASS 35.2 MB source, 38.4 MB mixed file, tail-range playback, stop/episode/close guards, cleanup and source revalidation\n";
}
void fileOffsets(const QString& root)
{
    const auto path = QDir(root).filePath("offset-recording.wav"); require(writeSilentWave(path, 1000), "offset fixture");
    QFile file(path); require(file.open(QIODevice::ReadWrite) && file.seek(44), "offset data open");
    QByteArray pcm(32000, Qt::Uninitialized);
    for (qint64 i = 0; i < 16000; ++i) qToLittleEndian<qint16>(qint16((i - 8000) * 2), pcm.data() + i * 2);
    require(file.write(pcm) == pcm.size(), "offset data write"); file.close();
    std::atomic_bool cancelled{false}; const auto imported = media::importSoundRecording(root, path, cancelled);
    require(imported.success, imported.error);
    project::AudioClipDraft clip;
    clip.id = QUuid::createUuid().toString(QUuid::WithoutBraces); clip.assetId = imported.asset.id; clip.title = "Offset";
    clip.sourceDescription = "Original waveform"; clip.rightsStatus = "unknown"; clip.status = "accepted"; clip.createdAt = imported.asset.createdAt;
    clip.format = imported.format; clip.firstFrame = 123; clip.endFrame = 823;
    const QVariantMap asset{{"id", imported.asset.id}, {"relativePath", imported.asset.relativePath}, {"sha256", imported.asset.sha256}, {"fileSize", imported.asset.fileSize}};
    const QVariantMap source{{"clip", project::audioClipMap(clip)}, {"asset", asset}, {"startMilliseconds", 11},
        {"gain", 1}, {"dialogue", false}, {"duckForDialogue", false}};
    media::SoundMixFile output;
    require(output.prepare(root, {{"ready", true}, {"sources", QVariantList{source}}}, 978, 1088, cancelled), output.analysis().error);
    QFile rendered(output.path()); require(rendered.open(QIODevice::ReadOnly), "rendered offsets open"); const auto bytes = rendered.readAll();
    require(bytes.size() == 440, "offset render length");
    for (qint64 frame = 978; frame < 1088; ++frame) {
        const auto numerator = (frame - 528) * 16000;
        const auto i = 123 + numerator / 48000; const double fraction = double(numerator % 48000) / 48000;
        const auto expected = std::llround(((i - 8000) * 2) * (1 - fraction) + (((i + 1 - 8000) * 2)) * fraction);
        for (int channel = 0; channel < 2; ++channel)
            require(std::abs(qFromLittleEndian<qint16>(bytes.constData() + (frame - 978) * 4 + channel * 2) - expected) <= 1, "file clip offset/channel/window phase lost");
    }
    // 有声样例只参与文件数值验证，不向设备播放。
    std::cout << "PASS non-silent file clip offsets and selected-window sample phase; no non-silent device playback\n";
}
void largeDeviceRange()
{
    std::atomic_bool cancelled{false}; media::WaveAudioInfo format{2, 48000, 16, 4, 0, 0, 0};
    const auto result = platform::streamPcmAudio(format, media::maximumMixOutputBytes / 4,
        [](char* bytes, qint64 count) { std::fill_n(bytes, count, char{}); return count; }, cancelled, [&] { cancelled.store(true); });
    require(result.cancelled && !result.cleanupFailed && result.submittedBytes <= 153600 && result.maximumBufferedBytes <= 153600,
        "large device range unbounded or could not cancel: " + result.error);
    cancelled.store(false);
    require(!platform::streamPcmAudio(format, media::maximumMixOutputBytes / 4 + 1,
        [](char*, qint64) { return 0; }, cancelled).success, "device maximum ignored");
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir root;
    QCoreApplication::setOrganizationName("SceneForgeTests"); QCoreApplication::setApplicationName("StreamingMixTests");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, root.filePath("settings"));
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, root.filePath("settings"));
    try { kernel(); fileOffsets(root.path()); fileAndController(root.path()); largeDeviceRange(); return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
