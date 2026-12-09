#include "../src/project/projectcontroller.h"
#include "../src/project/projectpackageservice.h"
#include "../src/media/dialogueaudiocontroller.h"
#include "../src/media/soundaudiocontroller.h"
#include "../src/media/soundmixfile.h"
#include "../src/media/dialoguecandidate.h"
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
#include <QtEndian>
#include <cmath>
#include <functional>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace sceneforge;
namespace {
void require(bool ok, const QString& text) { if (!ok) throw std::runtime_error(text.toStdString()); }
void waitFor(const std::function<bool()>& ready)
{
    QElapsedTimer timer; timer.start();
    while (!ready() && timer.elapsed() < 10000) { QEventLoop loop; QTimer::singleShot(5, &loop, &QEventLoop::quit); loop.exec(); }
    require(ready(), "background timeout");
}
void save(project::ProjectController& c) { c.retrySave(); waitFor([&] { return c.saveStatus() == "saved"; }); }
QByteArray bytes(const QString& path) { QFile f(path); require(f.open(QIODevice::ReadOnly), f.errorString()); return f.readAll(); }
void db(const QString& path, const std::function<void(QSqlDatabase&)>& action)
{
    const auto name = QUuid::createUuid().toString();
    { auto connection = QSqlDatabase::addDatabase("QSQLITE", name); connection.setDatabaseName(path);
      require(connection.open(), connection.lastError().text()); action(connection); connection.close(); }
    QSqlDatabase::removeDatabase(name);
}
void sql(QSqlDatabase& c, const QString& text) { QSqlQuery q(c); require(q.exec(text), q.lastError().text()); }
QString scalar(QSqlDatabase& c, const QString& text) { QSqlQuery q(c); require(q.exec(text) && q.next(), q.lastError().text()); return q.value(0).toString(); }
void tone(const QString& path, qint16 level)
{
    require(writeSilentWave(path), "wave fixture"); QFile file(path); require(file.open(QIODevice::ReadWrite) && file.seek(44), file.errorString());
    QByteArray pcm(25600, '\0');
    for (int i = 0; i < pcm.size(); i += 2) qToLittleEndian<qint16>(level, pcm.data() + i);
    require(file.write(pcm) == pcm.size(), file.errorString());
}
QString line(project::ProjectController& c, const QString& language)
{
    require(c.saveDialogueLine(c.newDialogueSnapshot(), {{"text", "对白音量测试"}, {"language", language}, {"speakerKind", "narration"},
        {"characterId", ""}, {"delivery", QVariantMap{}}}), c.errorMessage());
    return c.dialogueLines().last().toMap().value("id").toString();
}
QVariantMap clip(project::ProjectController& c, const QString& id, int index = 0)
{ return c.dialogueAudioSnapshot(id).value("candidates").toList()[index].toMap(); }
QString importVoice(project::ProjectController& c, media::DialogueAudioController& audio, const QString& id, const QString& path)
{
    require(audio.importRecording(id, QUrl::fromLocalFile(path), "录音", "原创样例", "authorized", "自有样例"), audio.message());
    waitFor([&] { return !audio.busy(); }); require(audio.status() == "completed", audio.message());
    return c.dialogueAudioSnapshot(id).value("candidates").toList().last().toMap().value("id").toString();
}
QVariantMap settings(double gain, bool muted = false) { return {{"gain", gain}, {"muted", muted}}; }
// 有声样例仅作文件数值验证，不向音频设备播放。
int mixedSample(const QString& root, const QVariantMap& plan)
{
    std::atomic_bool cancelled(false); media::SoundMixFile mix;
    require(mix.prepare(root, plan, 0, plan.value("durationFrames").toLongLong(), cancelled), mix.analysis().error);
    QFile f(mix.path()); require(f.open(QIODevice::ReadOnly) && f.seek(10000 * 4), f.errorString());
    const auto sample = f.read(4); require(sample.size() == 4, "missing mixed sample");
    QString error; require(mix.verifySources(cancelled, &error), error);
    return qFromLittleEndian<qint16>(sample.constData());
}
void workflow(const QString& root)
{
    const auto voiceFile = QDir(root).filePath("对白 原件.wav"), musicFile = QDir(root).filePath("音乐.wav"); tone(voiceFile, 2000); tone(musicFile, 1000);
    const auto original = bytes(voiceFile);
    project::ProjectController c; media::DialogueAudioController audio(&c); media::SoundAudioController sound(&c);
    require(c.setLibraryRoot(root) && c.createProject("对白独立混音", {}, "series"), c.errorMessage());
    const auto zh = line(c, "中文"), voice = importVoice(c, audio, zh, voiceFile), alternative = importVoice(c, audio, zh, voiceFile);
    require(c.editDialogueAudio(c.dialogueAudioSnapshot(zh), voice, {{"status", "accepted"}}), c.errorMessage());
    const auto en = line(c, "English"), english = importVoice(c, audio, en, voiceFile);
    require(c.editDialogueAudio(c.dialogueAudioSnapshot(en), english, {{"status", "accepted"}}), c.errorMessage());
    const auto englishBefore = clip(c, en), alternativeBefore = clip(c, zh, 1);
    const auto path = c.currentProjectPath(), database = QDir(path).filePath("project.sqlite"), episode = c.currentEpisodeId();
    const auto oldPlan = c.soundMixSnapshot("中文"); const int full = mixedSample(path, oldPlan); require(std::abs(full - 2000) <= 1, "baseline signal");
    const auto baseline = c.dialogueAudioSnapshot(zh);
    require(c.editDialogueAudio(baseline, voice, {{"mixSettings", settings(.5)}}), c.errorMessage());
    require(!c.editDialogueAudio(baseline, voice, {{"mixSettings", settings(2)}}), "stale overwrite allowed");
    require(!sound.previewMix(oldPlan) && !sound.busy(), "old mix plan accepted");
    const int half = mixedSample(path, c.soundMixSnapshot("中文")); require(std::abs(full - 2 * half) <= 2, "saved gain not applied to actual PCM");
    require(clip(c, en) == englishBefore && clip(c, zh, 1) == alternativeBefore && !clip(c, zh).value("stale").toBool()
        && clip(c, zh).value("status") == "accepted", "other language/take/input state changed");
    project::DialogueAudioDraft decoded; QString error;
    require(media::decodeDialogueCandidate(clip(c, zh), &decoded, &error), error);
    std::atomic_bool cancelled(false);
    const auto source = media::readRecordingFrames(path, clip(c, zh).value("asset").toMap(), decoded.format, decoded.firstFrame, decoded.endFrame, cancelled);
    require(source.success && qFromLittleEndian<qint16>(source.pcm.constData() + 1000) == 2000 && bytes(voiceFile) == original, "source preview was attenuated/mutated");
    const auto before = c.dialogueAudioSnapshot(zh);
    for (const auto& invalid : QVariantList{settings(-1), settings(4.01), settings(std::numeric_limits<double>::infinity()),
        settings(std::numeric_limits<double>::quiet_NaN()), QVariantMap{{"gain", "1"}, {"muted", false}}, QVariantMap{{"gain", 1}, {"muted", 1}}, QVariantMap{}})
        require(!c.editDialogueAudio(before, voice, {{"mixSettings", invalid}}) && c.dialogueAudioSnapshot(zh) == before, "invalid settings changed state");
    require(c.beginAudioIo(), c.errorMessage());
    require(!c.editDialogueAudio(before, voice, {{"mixSettings", settings(2)}}), "busy edit accepted"); c.endAudioIo();
    db(database, [](auto& connection) { sql(connection, "CREATE TRIGGER deny_mix BEFORE INSERT ON dialogue_lines BEGIN SELECT RAISE(ABORT,'test'); END"); });
    require(!c.editDialogueAudio(before, voice, {{"mixSettings", settings(2)}}) && c.dialogueAudioSnapshot(zh) == before, "failed save changed state");
    db(database, [](auto& connection) { sql(connection, "DROP TRIGGER deny_mix"); });
    require(c.saveSoundCue(c.soundCueSnapshot(), {{"title", "背景音乐"}, {"category", "music"}, {"duckForDialogue", true}}), c.errorMessage());
    const auto cue = c.soundCues().first().toMap().value("id").toString();
    require(sound.importRecording(cue, QUrl::fromLocalFile(musicFile), "背景", "原创样例", "authorized", "自有样例"), sound.message());
    waitFor([&] { return !sound.busy(); }); require(sound.status() == "completed", sound.message());
    const auto candidate = c.soundCueSnapshot(cue).value("candidates").toList().first().toMap().value("id").toString();
    require(c.editSoundCandidate(c.soundCueSnapshot(cue), candidate, {{"status", "accepted"}}), c.errorMessage());
    const auto withVoice = c.soundMixSnapshot("中文"); require(withVoice.value("sources").toList().size() == 2, "missing active source");
    const auto ducked = mixedSample(path, withVoice); require(ducked > 1000 && ducked < 2000, "background ducking not exercised");
    for (const auto& mix : {settings(.5, true), settings(0)}) {
        require(c.editDialogueAudio(c.dialogueAudioSnapshot(zh), voice, {{"mixSettings", mix}}), c.errorMessage());
        const auto plan = c.soundMixSnapshot("中文"); require(plan.value("sources").toList().size() == 1 && plan.value("ready").toBool(), "muted voice included");
        require(std::abs(mixedSample(path, plan) - 1000) <= 1, "muted voice still ducks background");
    }
    require(c.editDialogueAudio(c.dialogueAudioSnapshot(zh), voice, {{"mixSettings", settings(.75, true)}}) && c.closeProject() && c.openProject(path), c.errorMessage());
    require(clip(c, zh).value("mixSettings").toMap() == settings(.75, true) && clip(c, en) == englishBefore, "reopen lost settings/isolation");
    require(c.duplicateEpisode(episode), c.errorMessage()); save(c);
    const auto copied = c.dialogueLines().first().toMap().value("id").toString();
    require(clip(c, copied).value("mixSettings").toMap() == settings(.75, true) && clip(c, copied).value("status") == "candidate", "copy settings or adoption wrong");
    require(c.removeEpisode(c.currentEpisodeId()) && c.selectEpisode(episode), c.errorMessage()); save(c); require(c.closeProject(), c.errorMessage());
    project::ProjectRepository repo; project::ProjectInfo info;
    require(repo.setLibraryRoot(root, &error) && repo.openProject(path, &info, &error), error); repo.closeProject();
    for (int mode = 0; mode < 4; ++mode) {
        project::ProjectPackageContents contents; contents.media = mode != 1; contents.storyAndScript = mode != 2; contents.storyboard = mode != 3;
        project::ProjectInfo restored; const auto package = QDir(root).filePath(QString("mix-%1.sfpackage").arg(mode));
        require(project::ProjectPackageService::createPackage(info, package, contents, &error)
            && project::ProjectPackageService::restorePackage(package, root, &restored, &error) && c.openProject(restored.path), error + c.errorMessage());
        if (mode == 2) require(c.dialogueLines().isEmpty(), "excluded story leaked mix data");
        else require(clip(c, zh).value("mixSettings").toMap() == settings(.75, true) && clip(c, zh).value("fileMissing").toBool() == (mode == 1), "package scope lost mix data");
        require(c.closeProject(), c.errorMessage());
    }
    require(c.openProject(path) && c.editDialogueAudio(c.dialogueAudioSnapshot(zh), voice, {{"mixSettings", settings(1)}}), c.errorMessage());
    require(!clip(c, zh).contains("mixSettings") && bytes(voiceFile) == original && clip(c, zh, 1).value("id") == alternative, "reset/source invariant failed");
    require(c.closeProject(), c.errorMessage());
    QString legacy;
    db(database, [&](auto& connection) { legacy = scalar(connection, "SELECT group_concat(data_json,'|') FROM dialogue_lines"); sql(connection, "DROP TABLE IF EXISTS edit_sequence_history"); sql(connection, "DROP TABLE IF EXISTS edit_sequence_versions"); sql(connection, "DROP TABLE IF EXISTS subtitle_tracks"); sql(connection, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(connection, "PRAGMA user_version=33"); });
    require(c.openProject(path) && c.closeProject(), c.errorMessage());
    db(database, [&](auto& connection) { require(scalar(connection, "PRAGMA user_version") == "64" && scalar(connection, "SELECT group_concat(data_json,'|') FROM dialogue_lines") == legacy, "migration rewrote legacy JSON"); });
    require(!QDir(QDir(path).filePath("backups/migrations")).entryList({"before-schema-34-*.sqlite"}, QDir::Files).isEmpty(), "missing migration backup");
    db(database, [](auto& connection) { sql(connection, "DROP TABLE IF EXISTS edit_sequence_history"); sql(connection, "DROP TABLE IF EXISTS edit_sequence_versions"); sql(connection, "DROP TABLE IF EXISTS subtitle_tracks"); sql(connection, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(connection, "PRAGMA user_version=33"); sql(connection, "UPDATE dialogue_lines SET data_json=json_set(data_json,'$.audioCandidates[0].mixSettings',json('{\"gain\":1,\"muted\":false}'))"); });
    QByteArray savedBytes;
    for (int version : {25, 26, 31, 32, 33}) {
        db(database, [&](auto& connection) { sql(connection, "DROP TABLE IF EXISTS edit_sequence_history"); sql(connection, "DROP TABLE IF EXISTS edit_sequence_versions"); sql(connection, "DROP TABLE IF EXISTS subtitle_tracks"); sql(connection, "PRAGMA user_version=" + QString::number(version)); });
        savedBytes = bytes(database);
        require(!c.openProject(path) && bytes(database) == savedBytes, "future default settings partially migrated schema " + QString::number(version));
    }
    db(database, [](auto& connection) { sql(connection, "DROP TABLE IF EXISTS edit_sequence_history"); sql(connection, "DROP TABLE IF EXISTS edit_sequence_versions"); sql(connection, "DROP TABLE IF EXISTS subtitle_tracks"); sql(connection, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(connection, "PRAGMA user_version=34"); sql(connection, "UPDATE dialogue_lines SET data_json=json_set(data_json,'$.audioCandidates[0].mixSettings.gain','bad')"); });
    savedBytes = bytes(database); require(!c.openProject(path) && bytes(database) == savedBytes, "corrupt settings accepted/changed");
    std::cout << "PASS actual PCM gain, silent dialogue/ducking, original/take/language isolation, stale/busy/atomic failure, reopen/copy/package, v33 migration and premature-field rejection before any v25/v26/v31/v32/v33 write\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir root;
    QCoreApplication::setOrganizationName("SceneForgeTests"); QCoreApplication::setApplicationName("DialogueMixTests");
    QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, root.filePath("settings"));
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, root.filePath("system-settings"));
    try { require(root.isValid(), "temporary root"); workflow(root.path()); return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
