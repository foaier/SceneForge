#include "../src/project/projectcontroller.h"
#include "../src/project/projectpackageservice.h"
#include "../src/media/dialogueaudiocontroller.h"
#include "../src/media/soundaudiocontroller.h"
#include "../src/platform/pcmaudiostream.h"
#include "highresolutionwavefixture.h"
#include "wavefixture.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QSettings>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>
#include <algorithm>
#include <iostream>
#include <source_location>
#include <stdexcept>

using namespace sceneforge;
namespace {
void require(bool ok, const QString& message, const std::source_location& where = std::source_location::current())
{ if (!ok) throw std::runtime_error((QStringLiteral("line %1: ").arg(where.line()) + message).toStdString()); }
void waitFor(const std::function<bool()>& predicate)
{
    QElapsedTimer clock; clock.start();
    while (!predicate() && clock.elapsed() < 30000) { QEventLoop loop; QTimer::singleShot(10, &loop, &QEventLoop::quit); loop.exec(); }
    require(predicate(), "async timeout");
}
QByteArray bytes(const QString& path) { QFile f(path); require(f.open(QIODevice::ReadOnly), f.errorString()); return f.readAll(); }
QString id(const QVariantList& items) { return items.first().toMap().value("id").toString(); }
QVariantMap firstClip(project::ProjectController& c, const QString& line)
{ return c.dialogueAudioSnapshot(line).value("candidates").toList().first().toMap(); }
void db(const QString& path, const std::function<void(QSqlDatabase&)>& action)
{
    const auto name = QUuid::createUuid().toString();
    { auto connection = QSqlDatabase::addDatabase("QSQLITE", name); connection.setDatabaseName(path);
      require(connection.open(), connection.lastError().text()); action(connection); connection.close(); }
    QSqlDatabase::removeDatabase(name);
}
void sql(QSqlDatabase& db, const QString& text) { QSqlQuery q(db); require(q.exec(text), q.lastError().text()); }
QString scalar(QSqlDatabase& db, const QString& text)
{ QSqlQuery q(db); require(q.exec(text) && q.next(), q.lastError().text()); return q.value(0).toString(); }
QString addLine(project::ProjectController& c)
{
    require(c.saveDialogueLine(c.newDialogueSnapshot(), {{"text", "测试录音"}, {"language", "中文"}, {"speakerKind", "narration"},
        {"characterId", ""}, {"delivery", QVariantMap{}}}), c.errorMessage()); return id(c.dialogueLines());
}
void devices()
{
    std::atomic_bool stop(false);
    for (int bits : {24, 32}) for (bool floating : {false, true}) {
        if (floating && bits != 32) continue;
        media::WaveAudioInfo format{2, 48000, bits, bits / 4, 4800, 0, 4800 * bits / 4}; format.floatingPoint = floating;
        qint64 sourceBytes = 0, lastPosition = 0; int notifications = 0;
        const auto read = [&](char* target, qint64 count) { sourceBytes += count; std::fill_n(target, count, char{}); return count; };
        const auto result = platform::streamPcmAudio(format, 4800, read, stop, {}, [&](qint64 frame) {
            require(frame >= lastPosition && frame <= 4800, "device frame clock changed scale"); lastPosition = frame; ++notifications; return true;
        });
        require(result.success && result.submittedBytes == 4800 * 4 && sourceBytes == format.dataBytes && notifications > 0
            && !result.warning.isEmpty() && result.maximumBufferedBytes <= 4 * 9600 * 4, "high depth stream: " + result.error);
        const auto cancelled = platform::streamPcmAudio(format, 480000, read, stop, [&] { stop.store(true); });
        require(cancelled.cancelled && !cancelled.success && !cancelled.cleanupFailed, "high depth stream cancellation"); stop.store(false);
    }
    std::cout << "PASS silent 24/32-bit integer and float stereo device streams, converted byte count, frame clock, cancel and restart\n";
}
void workflow(const QString& root)
{
    project::ProjectController c; media::DialogueAudioController voice(&c); media::SoundAudioController sound(&c);
    require(c.setLibraryRoot(root) && c.createProject("高位深录音", {}, "series"), c.errorMessage()); const auto line = addLine(c);
    const auto file = QDir(root).filePath("float.wav"), music = QDir(root).filePath("music.wav");
    require(writeWaveFixture(file, highResolutionWave(QByteArray(4800 * 4, '\0'), 32, true, true))
        && writeWaveFixture(music, highResolutionWave(QByteArray(4800 * 4, '\0'), 32, false, true, 24)), "fixtures");
    require(voice.importRecording(line, QUrl::fromLocalFile(file), "Float", "原创静音", "authorized", "测试自制"), voice.message());
    waitFor([&] { return !voice.busy(); }); require(voice.status() == "completed", voice.message());
    const auto clip = firstClip(c, line).value("id").toString();
    require(c.editDialogueAudio(c.dialogueAudioSnapshot(line), clip, {{"status", "accepted"}}), c.errorMessage());
    require(voice.preview(line, clip), voice.message()); waitFor([&] { return !voice.busy(); });
    require(voice.status() == "completed" && voice.message().contains("16 位"), voice.message());
    require(c.saveSoundCue(c.soundCueSnapshot(), {{"title", "24-in-32"}, {"category", "music"}}), c.errorMessage());
    const auto cue = id(c.soundCues());
    require(sound.importRecording(cue, QUrl::fromLocalFile(music), "有效24位", "原创静音", "authorized", "测试自制"), sound.message());
    waitFor([&] { return !sound.busy(); }); require(sound.status() == "completed", sound.message());
    const auto candidate = id(c.soundCueSnapshot(cue).value("candidates").toList());
    require(c.editSoundCandidate(c.soundCueSnapshot(cue), candidate, {{"status", "accepted"}}), c.errorMessage());
    require(sound.preview(cue, candidate), sound.message()); waitFor([&] { return !sound.busy(); });
    require(sound.status() == "completed" && sound.message().contains("16 位"), sound.message());
    require(sound.previewMix(c.soundMixSnapshot("中文")), sound.message()); waitFor([&] { return !sound.busy(); });
    require(sound.status() == "completed" && sound.mixReport().value("silent").toBool(), sound.message());
    const auto path = c.currentProjectPath(), database = QDir(path).filePath("project.sqlite");
    const auto before = c.soundCueSnapshot(cue), dialogue = firstClip(c, line);
    db(database, [&](auto& connection) {
        sql(connection, "CREATE TRIGGER deny_high_depth BEFORE INSERT ON sound_cues BEGIN SELECT RAISE(ABORT,'test failure'); END");
        const QDir originals(QDir(path).filePath("media/originals/sound-audio")); const auto files = originals.entryList(QDir::Files);
        require(sound.importRecording(cue, QUrl::fromLocalFile(music), "Fail", "Self", "unknown", {}), sound.message());
        waitFor([&] { return !sound.busy(); }); require(sound.status() == "failed" && c.soundCueSnapshot(cue) == before
            && originals.entryList(QDir::Files) == files, "high depth failed save leaked changes");
        sql(connection, "DROP TRIGGER deny_high_depth");
    });
    require(c.closeProject() && c.openProject(path) && firstClip(c, line) == dialogue && c.soundCueSnapshot(cue) == before, "format roundtrip: " + c.errorMessage());
    require(firstClip(c, line).value("format").toMap().value("encoding") == "float"
        && before.value("candidates").toList().first().toMap().value("format").toMap().value("validBitsPerSample") == 24, "format metadata lost");
    require(c.duplicateEpisode(c.currentEpisodeId()), c.errorMessage());
    const auto copy = c.dialogueLines().first().toMap().value("audioCandidates").toList().first().toMap();
    require(copy.value("format") == dialogue.value("format") && copy.value("status") == "candidate", "copied precision/status wrong");
    c.retrySave(); waitFor([&] { return c.saveStatus() == "saved"; });
    require(c.closeProject(), c.errorMessage());
    project::ProjectRepository repository; project::ProjectInfo info; QString error;
    require(repository.setLibraryRoot(root, &error) && repository.openProject(path, &info, &error), error); repository.closeProject();
    for (int mode = 0; mode < 3; ++mode) {
        project::ProjectPackageContents contents; contents.media = mode != 1; contents.storyAndScript = mode != 2;
        const auto package = QDir(root).filePath(QString::number(mode) + ".sfpackage"); project::ProjectInfo restored;
        require(project::ProjectPackageService::createPackage(info, package, contents, &error)
            && project::ProjectPackageService::restorePackage(package, root, &restored, &error) && c.openProject(restored.path), error + c.errorMessage());
        if (mode == 2) require(c.dialogueLines().isEmpty() && c.soundCues().isEmpty(), "excluded story leaked audio");
        else {
            const auto audio = firstClip(c, id(c.dialogueLines()));
            require(audio.value("format") == dialogue.value("format") && audio.value("fileMissing").toBool() == (mode == 1), "package precision/missing source flag");
        }
        require(c.closeProject(), c.errorMessage());
    }
    std::cout << "PASS high-depth dialogue/sound import, audition warning, mix, save failure, reopen, episode copy and packages\n";
}
void migration(const QString& root)
{
    project::ProjectController c; media::DialogueAudioController voice(&c); media::SoundAudioController sound(&c);
    require(c.setLibraryRoot(root) && c.createProject("Legacy samples", {}, "series"), c.errorMessage()); const auto line = addLine(c);
    const auto file = QDir(root).filePath("legacy.wav"); require(writeSilentWave(file, 100), "legacy fixture");
    require(voice.importRecording(line, QUrl::fromLocalFile(file), "Original", "Self", "unknown", {}), voice.message());
    waitFor([&] { return !voice.busy(); }); require(voice.status() == "completed", voice.message());
    require(c.saveSoundCue(c.soundCueSnapshot(), {{"title", "Legacy sound"}, {"category", "effect"}}), c.errorMessage());
    require(sound.importRecording(id(c.soundCues()), QUrl::fromLocalFile(file), "Original", "Self", "unknown", {}), sound.message());
    waitFor([&] { return !sound.busy(); }); require(sound.status() == "completed", sound.message());
    const auto path = c.currentProjectPath(), database = QDir(path).filePath("project.sqlite"); require(c.closeProject(), c.errorMessage());
    db(database, [&](auto& connection) { require(scalar(connection, "PRAGMA user_version") == "64", "new schema wrong"); });
    const QString select = "SELECT data_json FROM dialogue_lines LIMIT 1"; QString original;
    db(database, [&](auto& connection) { original = scalar(connection, select); sql(connection, "DROP TABLE IF EXISTS edit_sequence_history"); sql(connection, "DROP TABLE IF EXISTS edit_sequence_versions"); sql(connection, "DROP TABLE IF EXISTS subtitle_tracks"); sql(connection, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(connection, "PRAGMA user_version=29"); });
    require(c.openProject(path) && c.closeProject(), c.errorMessage());
    db(database, [&](auto& connection) { require(scalar(connection, select) == original && scalar(connection, "PRAGMA user_version") == "64", "migration rewrote old confirmation"); });
    require(QDir(QDir(path).filePath("backups/migrations")).entryList({"before-schema-30-*.sqlite"}, QDir::Files).size() == 1, "migration backup missing");
    for (const auto& mutation : {QStringLiteral("json_set(data_json,'$.audioCandidates[0].format.encoding','float')"),
                                QStringLiteral("json_set(data_json,'$.audioCandidates[0].format.bitsPerSample',24,'$.audioCandidates[0].format.frameBytes',3)"),
                                QStringLiteral("json_set(data_json,'$.audioCandidates[0].endFrame',0)")}) {
        db(database, [&](auto& connection) { sql(connection, "DROP TABLE IF EXISTS edit_sequence_history"); sql(connection, "DROP TABLE IF EXISTS edit_sequence_versions"); sql(connection, "DROP TABLE IF EXISTS subtitle_tracks"); sql(connection, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(connection, "PRAGMA user_version=29"); sql(connection, "UPDATE dialogue_lines SET data_json=" + mutation); });
        const auto before = bytes(database); require(!c.openProject(path) && bytes(database) == before, "invalid v29 upgraded or modified");
        db(database, [&](auto& connection) {
            require(scalar(connection, "PRAGMA user_version") == "29", "failed migration changed version");
            QSqlQuery q(connection); q.prepare("UPDATE dialogue_lines SET data_json=?"); q.addBindValue(original); require(q.exec(), q.lastError().text());
        });
    }
    require(c.openProject(path) && c.closeProject(), c.errorMessage());
    QString oldSound;
    db(database, [&](auto& connection) {
        oldSound = scalar(connection, "SELECT data_json FROM sound_cues LIMIT 1");
        sql(connection, "DROP TABLE IF EXISTS edit_sequence_history"); sql(connection, "DROP TABLE IF EXISTS edit_sequence_versions"); sql(connection, "DROP TABLE IF EXISTS subtitle_tracks"); sql(connection, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(connection, "PRAGMA user_version=29");
        sql(connection, "UPDATE sound_cues SET data_json=json_set(data_json,'$.candidates[0].format.validBitsPerSample',12)");
    });
    const auto invalidSound = bytes(database); require(!c.openProject(path) && bytes(database) == invalidSound, "v29 accepted new sound format");
    db(database, [&](auto& connection) {
        QSqlQuery q(connection); q.prepare("UPDATE sound_cues SET data_json=?"); q.addBindValue(oldSound); require(q.exec(), q.lastError().text());
    });
    require(c.openProject(path) && c.closeProject(), c.errorMessage());
    std::cout << "PASS v29-to-v30 backup, unchanged JSON, conflicting new formats and invalid ranges rejected without changing old database\n";
}
void longFloatRecording(const QString& root)
{
    project::ProjectController c; media::DialogueAudioController voice(&c);
    require(c.setLibraryRoot(root) && c.createProject("Long float", {}, "series"), c.errorMessage()); const auto line = addLine(c);
    const auto file = QDir(root).filePath("long-float.wav");
    require(writeWaveFixture(file, highResolutionWave(QByteArray(34 * 1024 * 1024, '\0'), 32, true, true)), "long float fixture");
    require(voice.importRecording(line, QUrl::fromLocalFile(file), "Long float", "Self", "unknown", {}), voice.message());
    waitFor([&] { return !voice.busy(); }); require(voice.status() == "completed", voice.message());
    const auto before = c.dialogueAudioSnapshot(line), audio = firstClip(c, line); const auto clip = audio.value("id").toString();
    require(voice.previewWhole(line, clip), voice.message()); waitFor([&] { return voice.status() == "playing" || !voice.busy(); });
    require(voice.status() == "playing" && c.audioIoBusy() && !c.closeProject(), voice.message());
    voice.cancel(); waitFor([&] { return !voice.busy(); });
    require(voice.status() == "cancelled" && !c.audioIoBusy() && c.dialogueAudioSnapshot(line) == before, "long float cancellation changed recording");
    require(c.editDialogueAudio(before, clip, {{"clipStartSeconds", .1}, {"clipEndSeconds", .2}}) && voice.preview(line, clip), c.errorMessage());
    waitFor([&] { return !voice.busy(); }); require(voice.status() == "completed" && voice.message().contains("16 位"), voice.message());
    std::cout << "PASS >32 MiB float recording scan, stream start/cancel, I/O guard, exact short range and restart\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir root;
    QCoreApplication::setOrganizationName("SceneForgeTests"); QCoreApplication::setApplicationName("HighResolutionAudioTests");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, root.filePath("settings"));
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, root.filePath("settings"));
    try { devices(); workflow(root.filePath("workflow")); migration(root.filePath("migration")); longFloatRecording(root.filePath("long")); return 0; }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
