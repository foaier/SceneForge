#include "../src/platform/pcmaudiostream.h"
#include "../src/media/wavestreamjob.h"
#include "../src/media/dialogueaudiojob.h"
#include "../src/media/dialogueaudiocontroller.h"
#include "../src/media/soundaudiocontroller.h"
#include "../src/project/projectcontroller.h"
#include "wavefixture.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <algorithm>
#include <functional>
#include <iostream>
#include <stdexcept>

using namespace sceneforge;
namespace {
void require(bool ok, const QString& message) { if (!ok) throw std::runtime_error(message.toStdString()); }
QByteArray digest(const QString& path)
{
    QFile file(path); require(file.open(QIODevice::ReadOnly), file.errorString());
    QCryptographicHash hash(QCryptographicHash::Sha256); require(hash.addData(&file), "hash failed"); return hash.result();
}
void waitFor(const std::function<bool()>& condition)
{
    QElapsedTimer clock; clock.start();
    while (!condition() && clock.elapsed() < 30000) { QEventLoop loop; QTimer::singleShot(10, &loop, &QEventLoop::quit); loop.exec(); }
    require(condition(), "async timeout");
}
QVariantMap assetMap(const project::MediaAssetDraft& asset)
{ return {{"id", asset.id}, {"relativePath", asset.relativePath}, {"fileSize", asset.fileSize}, {"sha256", asset.sha256}}; }
void deviceStream()
{
    media::WaveAudioInfo format; format.channels = 1; format.bitsPerSample = 16; format.sampleRate = 16000; format.frameBytes = 2;
    std::atomic_bool cancelled(false); int calls = 0;
    const auto zeroes = [&](char* target, qint64 size) { ++calls; std::fill_n(target, size, char{}); return size; };
    auto result = platform::streamPcmAudio(format, 16000, zeroes, cancelled);
    require(result.success && result.submittedBytes == 32000 && calls == 5 && result.maximumBufferedBytes <= 25600, "ring buffers/complete stream failed: " + result.error);
    result = platform::streamPcmAudio(format, 16000, [](char*, qint64) { return qint64(0); }, cancelled);
    require(!result.success && !result.error.isEmpty(), "short read accepted");
    result = platform::streamPcmAudio(format, 1600, [](char*, qint64) -> qint64 { throw std::runtime_error("reader failed"); }, cancelled);
    require(!result.success && !result.cleanupFailed, "throwing reader leaked device");
    result = platform::streamPcmAudio(format, 16000 * 90, zeroes, cancelled, [&] { cancelled.store(true); });
    require(!result.success && result.cancelled && !result.cleanupFailed && result.submittedBytes <= 25600, "cancel did not clean streaming device");
    cancelled.store(false);
    result = platform::streamPcmAudio(format, 1600, zeroes, cancelled);
    require(result.success, "device could not restart: " + result.error);
    bool interrupt = false;
    result = platform::streamPcmAudio(format, 16000, zeroes, cancelled, [&] { interrupt = true; }, {}, nullptr, 5, [&] { return interrupt; });
    require(result.interrupted && !result.cancelled && !result.success && !result.cleanupFailed, "seek interruption was cancellation or leaked device");
    result = platform::streamPcmAudio(format, 1600, zeroes, cancelled);
    require(result.success, "device could not restart after seek interruption: " + result.error);
    result = platform::streamPcmAudio(format, 1600, zeroes, cancelled, {}, {}, nullptr, 5,
        []() -> bool { throw std::runtime_error("interrupt failure"); });
    require(!result.success && !result.cleanupFailed && !result.error.isEmpty(), "throwing interruption leaked device");
    format.frameBytes = 3; require(!platform::streamPcmAudio(format, 1600, zeroes, cancelled).success, "invalid format accepted");
    std::cout << "PASS real silent device ring refill, bounded memory, short read, cancel, restart and invalid format\n";
}
void verifiedSnapshot()
{
    QTemporaryDir root; const auto file = root.filePath("input.wav"); require(writeSilentWave(file), "fixture");
    std::atomic_bool cancelled(false);
    const auto imported = media::importDialogueRecording(root.path(), file, cancelled); require(imported.success, imported.error);
    const auto original = digest(file); const auto stored = QDir(root.path()).filePath(imported.asset.relativePath);
    const auto before = QDir(QDir::tempPath()).entryList({"sceneforge-audio-*"}, QDir::Dirs | QDir::NoDotAndDotDot);
    int started = 0, verified = 0;
    auto result = media::playWaveStream(root.path(), assetMap(imported.asset), imported.format, 1600, 6400, cancelled,
        [&](bool playing) { if (playing) ++started; else ++verified; });
    require(result.success && started == 1 && verified == 1 && result.submittedBytes == 9600
        && result.maximumBufferedBytes <= 25600 && digest(file) == original, "verified range stream failed: " + result.error);
    require(QDir(QDir::tempPath()).entryList({"sceneforge-audio-*"}, QDir::Dirs | QDir::NoDotAndDotDot) == before, "temporary audio snapshot leaked");
    result = media::playWaveStream(root.path(), assetMap(imported.asset), imported.format, 0, imported.format.frameCount, cancelled,
        [&](bool playing) { if (playing) { QFile f(stored); require(f.open(QIODevice::ReadWrite) && f.seek(100) && f.write("x", 1) == 1, "tamper fixture"); } });
    require(!result.success && result.error.contains("不一致"), "source change during playback not reported");
    started = 0;
    result = media::playWaveStream(root.path(), assetMap(imported.asset), imported.format, 0, 8000, cancelled,
        [&](bool) { ++started; });
    require(!result.success && started == 0, "tampered audio was played before verification");
    require(QDir(QDir::tempPath()).entryList({"sceneforge-audio-*"}, QDir::Dirs | QDir::NoDotAndDotDot) == before, "failed snapshot leaked");
    std::cout << "PASS verified temporary snapshot, exact range, source unchanged, concurrent source tampering, pre-play hash rejection, cleanup\n";
}
void largeControllerPreview()
{
    QTemporaryDir root; const auto file = root.filePath("long.wav");
    require(writeSilentWave(file, 1100000), "long fixture"); const auto original = digest(file);
    project::ProjectController c; media::DialogueAudioController dialogue(&c); media::SoundAudioController sound(&c);
    require(c.setLibraryRoot(root.path()) && c.createProject("Long recording", {})
        && c.saveDialogueLine(c.newDialogueSnapshot(), {{"text", "Test"}, {"language", "中文"}, {"speakerKind", "narration"}, {"characterId", ""}, {"delivery", QVariantMap{}}}), c.errorMessage());
    const auto line = c.dialogueLines().first().toMap().value("id").toString();
    require(dialogue.importRecording(line, QUrl::fromLocalFile(file), "Long", "Self", "authorized", "Silent test fixture"), dialogue.message());
    waitFor([&] { return !dialogue.busy(); }); require(dialogue.status() == "completed", dialogue.message());
    const auto clip = c.dialogueAudioSnapshot(line).value("candidates").toList().first().toMap().value("id").toString();
    auto before = c.dialogueAudioSnapshot(line);
    require(dialogue.previewWhole(line, clip), dialogue.message()); waitFor([&] { return dialogue.status() == "playing" || !dialogue.busy(); });
    require(dialogue.status() == "playing" && c.audioIoBusy(), dialogue.message());
    require(!c.closeProject(), "closed during streamed playback"); dialogue.cancel(); waitFor([&] { return !dialogue.busy(); });
    require(dialogue.status() == "cancelled" && !c.audioIoBusy() && c.dialogueAudioSnapshot(line) == before, "long cancellation changed candidate");
    require(c.editDialogueAudio(before, clip, {{"clipStartSeconds", 0.1}, {"clipEndSeconds", 0.4}}), c.errorMessage());
    require(dialogue.preview(line, clip), dialogue.message()); waitFor([&] { return !dialogue.busy(); }); require(dialogue.status() == "completed", dialogue.message());
    require(c.saveSoundCue(c.soundCueSnapshot(), {{"title", "Long ambience"}, {"category", "ambience"}}), c.errorMessage());
    const auto cue = c.soundCues().first().toMap().value("id").toString();
    require(sound.importRecording(cue, QUrl::fromLocalFile(file), "Long ambient recording", "Self", "authorized", "Silent test fixture"), sound.message());
    waitFor([&] { return !sound.busy(); }); require(sound.status() == "completed", sound.message());
    const auto soundClip = c.soundCueSnapshot(cue).value("candidates").toList().first().toMap().value("id").toString(); before = c.soundCueSnapshot(cue);
    require(sound.preview(cue, soundClip, true), sound.message()); waitFor([&] { return sound.status() == "playing" || !sound.busy(); });
    require(sound.status() == "playing" && c.audioIoBusy(), sound.message());
    require(!dialogue.preview(line, clip), "second player started before long stream stopped");
    sound.cancel(); waitFor([&] { return !sound.busy(); });
    require(sound.status() == "cancelled" && !c.audioIoBusy() && c.soundCueSnapshot(cue) == before && digest(file) == original, "long sound cancellation changed original");
    const auto path = c.currentProjectPath(); require(c.closeProject() && c.openProject(path), c.errorMessage());
    std::cout << "PASS >32 MiB dialogue/sound whole preview start/cancel, I/O guard, short range fallback and reopen\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir settings;
    QCoreApplication::setOrganizationName("SceneForgeTests"); QCoreApplication::setApplicationName("WaveStreamTests");
    QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, settings.path());
    try { deviceStream(); verifiedSnapshot(); largeControllerPreview(); }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
    return 0;
}
