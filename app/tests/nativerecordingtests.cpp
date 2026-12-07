#include "../src/media/dialogueaudiojob.h"
#include "../src/media/dialogueaudiocontroller.h"
#include "../src/media/soundaudiocontroller.h"
#include "../src/media/wavestreamjob.h"
#include "../src/project/projectcontroller.h"
#include "../src/project/projectpackageservice.h"
#include "../prototypes/native-audio-probe/encodedfixture.h"
#include "mp3fixture.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QSettings>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>
#include <functional>
#include <iostream>
#include <stdexcept>
#ifdef Q_OS_WIN
#include <windows.h>
#include <mfapi.h>
#endif

using namespace sceneforge;
namespace {
void require(bool ok, const QString& message) { if (!ok) throw std::runtime_error(message.toStdString()); }
QByteArray bytes(const QString& path) { QFile f(path); require(f.open(QIODevice::ReadOnly), "read fixture"); return f.readAll(); }
void waitFor(const std::function<bool()>& condition)
{
    QElapsedTimer time; time.start();
    while (!condition() && time.elapsed() < 15000) { QEventLoop loop; QTimer::singleShot(10, &loop, &QEventLoop::quit); loop.exec(); }
    require(condition(), "async timeout");
}
QVariantMap assetMap(const project::MediaAssetDraft& asset)
{ return {{"relativePath", asset.relativePath}, {"fileSize", asset.fileSize}, {"sha256", asset.sha256}, {"format", asset.format}}; }
void fileJobs(const QString& root, const QStringList& files)
{
    std::atomic_bool cancelled(false);
    const auto temporaryBefore = QDir(QDir::tempPath()).entryList({"sceneforge-audio-*"}, QDir::Dirs | QDir::NoDotAndDotDot);
    for (const auto& file : files) {
        const auto original = bytes(file); auto imported = media::importDialogueRecording(root, file, cancelled);
        require(imported.success, imported.error);
        const auto stored = QDir(root).filePath(imported.asset.relativePath);
        require(bytes(stored) == original && imported.asset.format == QFileInfo(file).suffix(), "original codec/bytes lost");
        auto read = media::readRecordingFrames(root, assetMap(imported.asset), imported.format, 1000, 6000, cancelled);
        require(read.success && read.pcm.size() == 5000 * imported.format.frameBytes, "compressed frame read: " + read.error);
        const auto streamed = media::playWaveStream(root, assetMap(imported.asset), imported.format, 0, 4800, cancelled);
        require(streamed.success && streamed.maximumBufferedBytes <= imported.format.sampleRate / 5 * imported.format.frameBytes * 4,
            "compressed stream failed: " + streamed.error);
        auto wrongFormat = imported.format; --wrongFormat.frameCount;
        require(!media::readRecordingFrames(root, assetMap(imported.asset), wrongFormat, 1000, 6000, cancelled).success, "changed decoder result accepted");
        QFile changed(stored); require(changed.open(QIODevice::ReadWrite) && changed.seek(70) && changed.write("x", 1) == 1, "tamper"); changed.close();
        read = media::readRecordingFrames(root, assetMap(imported.asset), imported.format, 0, 5000, cancelled);
        require(!read.success && read.error.contains("不一致"), "encoded original hash not checked");
        require(bytes(file) == original && media::removeUnregisteredRecording(root, imported.asset), "input changed or cleanup failed");
    }
    const auto bad = QDir(root).filePath("bad.aac"); QFile f(bad); require(f.open(QIODevice::WriteOnly) && f.write("broken audio") > 0, "bad fixture"); f.close();
    const auto result = media::importSoundRecording(root, bad, cancelled);
    require(!result.success && !result.error.isEmpty() && QDir(QDir(root).filePath("media/originals/sound-audio")).entryList(QDir::Files).isEmpty(), "corrupt import leaked file");
    cancelled.store(true); require(!media::importDialogueRecording(root, files.first(), cancelled).success, "pre-cancel ignored");
    require(QDir(QDir::tempPath()).entryList({"sceneforge-audio-*"}, QDir::Dirs | QDir::NoDotAndDotDot) == temporaryBefore, "decode temporary directories leaked");
    std::cout << "PASS MP3/AAC/M4A original preservation, exact decoded range, stream, SHA check, format mismatch, cancellation and cleanup\n";
}
void productWorkflow(const QString& root, const QString& mp3, const QString& m4a)
{
    project::ProjectController c; media::DialogueAudioController voice(&c); media::SoundAudioController sound(&c);
    require(c.setLibraryRoot(root) && c.createProject("Encoded recordings", {}, "series")
        && c.saveDialogueLine(c.newDialogueSnapshot(), {{"text", "Fixture line"}, {"language", "中文"}, {"speakerKind", "narration"}, {"characterId", ""}, {"delivery", QVariantMap{}}}), c.errorMessage());
    const auto line = c.dialogueLines().first().toMap().value("id").toString();
    require(voice.importRecording(line, QUrl::fromLocalFile(mp3), "MP3 recording", "Original fixture", "authorized", "Self-created silence"), voice.message());
    waitFor([&] { return !voice.busy(); }); require(voice.status() == "completed", voice.message());
    const auto clip = c.dialogueAudioSnapshot(line).value("candidates").toList().first().toMap().value("id").toString();
    require(c.editDialogueAudio(c.dialogueAudioSnapshot(line), clip, {{"status", "accepted"}, {"clipStartSeconds", .1}, {"clipEndSeconds", .6}}), c.errorMessage());
    require(c.saveSoundCue(c.soundCueSnapshot(), {{"title", "AAC music"}, {"category", "music"}}), c.errorMessage());
    const auto cue = c.soundCues().first().toMap().value("id").toString();
    require(sound.importRecording(cue, QUrl::fromLocalFile(m4a), "M4A music", "Original fixture", "authorized", "Self-created silence"), sound.message());
    waitFor([&] { return !sound.busy(); }); require(sound.status() == "completed", sound.message());
    const auto candidate = c.soundCueSnapshot(cue).value("candidates").toList().first().toMap().value("id").toString();
    require(c.editSoundCandidate(c.soundCueSnapshot(cue), candidate, {{"status", "accepted"}}), c.errorMessage());
    require(sound.previewMix(c.soundMixSnapshot("中文")), sound.message()); waitFor([&] { return !sound.busy(); });
    require(sound.status() == "completed" && sound.mixReport().value("silent").toBool(), "compressed mix: " + sound.message());
    auto before = c.soundCueSnapshot(cue);
    require(sound.importRecording(cue, QUrl::fromLocalFile(m4a), "Cancel", "Self", "unknown", {}), sound.message()); sound.cancel();
    waitFor([&] { return !sound.busy(); }); require(sound.status() == "cancelled" && c.soundCueSnapshot(cue) == before, "cancel committed encoded import");
    const auto path = c.currentProjectPath();
    const auto connectionName = QUuid::createUuid().toString();
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", connectionName); db.setDatabaseName(QDir(path).filePath("project.sqlite"));
        require(db.open(), "database open"); QSqlQuery q(db);
        require(q.exec("CREATE TRIGGER deny_encoded BEFORE INSERT ON sound_cues BEGIN SELECT RAISE(ABORT,'test failure'); END"), "trigger");
        const auto originals = QDir(QDir(path).filePath("media/originals/sound-audio")).entryList(QDir::Files);
        require(sound.importRecording(cue, QUrl::fromLocalFile(m4a), "Fail", "Self", "unknown", {}), sound.message());
        waitFor([&] { return !sound.busy(); });
        require(sound.status() == "failed" && c.soundCueSnapshot(cue) == before
            && QDir(QDir(path).filePath("media/originals/sound-audio")).entryList(QDir::Files) == originals, "failed encoded save leaked data");
        require(q.exec("DROP TRIGGER deny_encoded"), "drop trigger"); db.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
    require(c.closeProject() && c.openProject(path) && c.soundCueSnapshot(cue) == before, "encoded records did not reopen");
    require(voice.previewSequence("中文"), voice.message()); waitFor([&] { return !voice.busy(); }); require(voice.status() == "completed", voice.message());
    require(c.closeProject(), c.errorMessage());
    project::ProjectRepository repository; project::ProjectInfo info; QString error;
    require(repository.setLibraryRoot(root, &error) && repository.openProject(path, &info, &error), error); repository.closeProject();
    for (int mode = 0; mode < 3; ++mode) {
        project::ProjectPackageContents contents; contents.media = mode != 1; contents.storyAndScript = mode != 2;
        const auto package = QDir(root).filePath(QString::number(mode) + ".sfpackage"); project::ProjectInfo restored;
        require(project::ProjectPackageService::createPackage(info, package, contents, &error)
            && project::ProjectPackageService::restorePackage(package, root, &restored, &error) && c.openProject(restored.path), error + c.errorMessage());
        if (mode == 2) require(c.soundCues().isEmpty() && c.dialogueLines().isEmpty()
            && !QDir(QDir(restored.path).filePath("media/originals/sound-audio")).exists(), "story exclusion leaked encoded originals");
        else {
            const auto restoredClip = c.dialogueAudioSnapshot(line).value("candidates").toList().first().toMap();
            require(restoredClip.value("asset").toMap().value("format") == "mp3" && restoredClip.value("fileMissing").toBool() == (mode == 1), "encoded package identity/missing flag");
            if (!mode) {
                require(voice.preview(line, clip), voice.message()); waitFor([&] { return !voice.busy(); }); require(voice.status() == "completed", voice.message());
            }
        }
        require(c.closeProject(), c.errorMessage());
    }
    std::cout << "PASS encoded dialogue/sound import, acceptance, mixing, cancel, failed-save cleanup, reopen, language sequence and package scopes\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir root;
    QCoreApplication::setOrganizationName("SceneForgeTests"); QCoreApplication::setApplicationName("NativeRecordingTests");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, root.filePath("settings"));
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, root.filePath("settings"));
    try {
#ifdef Q_OS_WIN
        require(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) && SUCCEEDED(MFStartup(MF_VERSION)), "native fixture runtime");
#endif
        QString error; const auto mp3 = root.filePath(QStringLiteral("中文 录音.mp3")), m4a = root.filePath("music.m4a"), aac = root.filePath("effect.aac");
        require(writeSilentMp3(mp3) && writeEncodedSilence(m4a, false, &error) && writeEncodedSilence(aac, false, &error), error);
        fileJobs(root.path(), {mp3, m4a, aac}); productWorkflow(root.path(), mp3, m4a);
#ifdef Q_OS_WIN
        MFShutdown(); CoUninitialize();
#endif
        return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
