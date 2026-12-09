#include "../src/media/speechgenerationcontroller.h"
#include "../src/project/projectcontroller.h"
#include "../src/project/projectpackageservice.h"
#include "../src/project/speechprovenance.h"
#include "wavefixture.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonDocument>
#include <QSettings>
#include <QSqlError>
#include <QSqlQuery>
#include <QTimer>
#include <QUuid>
#include <iostream>
#include <stdexcept>

using namespace sceneforge;
namespace {
void require(bool ok, const QString& message) { if (!ok) throw std::runtime_error(message.toStdString()); }
void waitFor(const std::function<bool()>& predicate)
{
    QElapsedTimer clock; clock.start();
    while (!predicate() && clock.elapsed() < 15000) { QEventLoop loop; QTimer::singleShot(10, &loop, &QEventLoop::quit); loop.exec(); }
    require(predicate(), "Async operation timed out");
}
QByteArray bytes(const QString& path) { QFile file(path); require(file.open(QIODevice::ReadOnly), file.errorString()); return file.readAll(); }
void db(const QString& path, const std::function<void(QSqlDatabase&)>& action)
{
    const auto name = QUuid::createUuid().toString();
    { auto connection = QSqlDatabase::addDatabase("QSQLITE", name); connection.setDatabaseName(path);
      require(connection.open(), connection.lastError().text()); action(connection); connection.close(); }
    QSqlDatabase::removeDatabase(name);
}
void sql(QSqlDatabase& connection, const QString& statement) { QSqlQuery q(connection); require(q.exec(statement), q.lastError().text()); }
QString scalar(QSqlDatabase& connection, const QString& statement) { QSqlQuery q(connection); require(q.exec(statement) && q.next(), q.lastError().text()); return q.value(0).toString(); }
void save(project::ProjectController& c) { c.retrySave(); waitFor([&] { return c.saveStatus() == "saved"; }); }
QString addLine(project::ProjectController& c, const QString& text)
{
    require(c.saveDialogueLine(c.newDialogueSnapshot(), {{"text", text}, {"language", "中文"}, {"speakerKind", "narration"},
        {"characterId", ""}, {"delivery", QVariantMap{{"emotion", "难过"}}}}), c.errorMessage());
    return c.dialogueLines().last().toMap().value("id").toString();
}
QVariantList candidates(project::ProjectController& c, const QString& line) { return c.dialogueAudioSnapshot(line).value("candidates").toList(); }
void generated(media::SpeechGenerationController& speech, const QString& line, const QString& voice, int rate = 0)
{
    require(speech.prepare(line) && speech.generate(voice, rate, true), speech.message());
    waitFor([&] { return !speech.busy(); }); require(speech.status() == "ready" && speech.previewReady(), speech.message());
}
void verifyWorkflow(const QString& root, const platform::NativeSpeechVoice& voice)
{
    project::ProjectController c; media::SpeechGenerationController speech(&c);
    require(c.setLibraryRoot(root) && c.createProject("Native speech", {}, "series"), c.errorMessage());
    const auto line = addLine(c, "天亮后，我们在车站见。"), other = addLine(c, "另一句保持原样。");
    const auto otherBefore = c.dialogueAudioSnapshot(other);
    const auto path = c.currentProjectPath(), database = QDir(path).filePath("project.sqlite");
    require(speech.refreshVoices(), speech.message()); waitFor([&] { return !speech.busy(); });
    require(!speech.voices().isEmpty() && speech.saveDefaults(voice.id, -2), speech.message());
    require(media::loadSpeechSettings().voice == voice && media::loadSpeechSettings().rate == -2, "Settings not persisted");
    require(speech.prepare(line) && !speech.generate(voice.id, 0, false) && !speech.generate("missing voice", 0, true), "Unconfirmed/missing voice request accepted");
    auto changedVoice = voice; changedVoice.name += " changed";
    require(!speech.generateConfirmedVoice(changedVoice, 0, true) && speech.status() == "failed" && !speech.busy(), "Confirmed voice silently changed");
    generated(speech, line, voice.id, -2);
    require(candidates(c, line).isEmpty() && !c.audioIoBusy(), "Preview automatically became candidate or kept I/O lock");
    require(!speech.generate(voice.id, 0, true) && speech.previewReady(), "Regeneration silently discarded preview");
    require(speech.retain("第一次生成"), speech.message()); waitFor([&] { return !speech.busy(); });
    require(speech.status() == "completed" && !speech.previewReady() && candidates(c, line).size() == 1, speech.message());
    auto first = candidates(c, line).first().toMap(); const auto origin = first.value("generation").toMap();
    require(first.value("status") == "candidate" && first.value("rightsStatus") == "unknown" && origin.value("rate") == -2
        && origin.value("voiceId") == voice.id && origin.value("limitationsAcknowledged").toBool(), "Generation identity/status/rights/rate lost");
    const auto assetPath = QDir(path).filePath(first.value("asset").toMap().value("relativePath").toString());
    const auto original = bytes(assetPath);
    require(original.size() > 44 && first.value("inputSnapshot").toMap().value("text") == "天亮后，我们在车站见。", "Input/audio missing");
    const auto id = first.value("id").toString();
    require(!c.editDialogueAudio(c.dialogueAudioSnapshot(line), id, {{"generation", QVariantMap{}}}), "Provenance allowed user overwrite");
    require(c.editDialogueAudio(c.dialogueAudioSnapshot(line), id, {{"sourceDescription", "额外使用说明"}, {"status", "accepted"}}), c.errorMessage());
    generated(speech, line, voice.id, 3); require(speech.retain("第二次生成"), speech.message()); waitFor([&] { return !speech.busy(); });
    require(speech.status() == "completed" && candidates(c, line).size() == 2
        && candidates(c, line).first().toMap().value("status") == "accepted" && bytes(assetPath) == original
        && c.dialogueAudioSnapshot(other) == otherBefore, "Regeneration replaced adopted audio or another line");
    generated(speech, line, voice.id);
    const auto beforeCancel = c.dialogueAudioSnapshot(line);
    const auto cancelFiles = QDir(QDir(path).filePath("media/originals/dialogue-audio")).entryList(QDir::Files);
    require(speech.retain("取消保留"), speech.message()); speech.cancel(); waitFor([&] { return !speech.busy(); });
    require(speech.status() == "cancelled" && speech.previewReady() && c.dialogueAudioSnapshot(line) == beforeCancel
        && QDir(QDir(path).filePath("media/originals/dialogue-audio")).entryList(QDir::Files) == cancelFiles, "Cancelled retention wrote a candidate or lost preview");
    const auto beforeFailure = c.dialogueAudioSnapshot(line);
    const auto files = QDir(QDir(path).filePath("media/originals/dialogue-audio")).entryList(QDir::Files);
    db(database, [](auto& connection) { sql(connection, "CREATE TRIGGER deny_speech BEFORE INSERT ON dialogue_lines BEGIN SELECT RAISE(ABORT,'blocked'); END"); });
    require(speech.retain("失败后可重试"), speech.message()); waitFor([&] { return !speech.busy(); });
    require(speech.status() == "failed" && speech.previewReady() && c.dialogueAudioSnapshot(line) == beforeFailure
        && QDir(QDir(path).filePath("media/originals/dialogue-audio")).entryList(QDir::Files) == files, "Failed save leaked candidate/file or destroyed preview");
    db(database, [](auto& connection) { sql(connection, "DROP TRIGGER deny_speech"); });
    require(speech.retain("重新保留"), speech.message()); waitFor([&] { return !speech.busy(); }); require(speech.status() == "completed", speech.message());
    require(speech.prepare(line) && speech.generate(voice.id, -10, true), speech.message());
    require(c.audioIoBusy() && !c.closeProject(), "Active generation did not protect project"); speech.cancel(); waitFor([&] { return !speech.busy(); });
    require(speech.status() == "cancelled" && !speech.previewReady() && candidates(c, line).size() == 3 && !c.audioIoBusy(), speech.message());
    generated(speech, line, voice.id);
    // 编辑接口只接收用户可编辑字段。
    QVariantMap fields{{"text", "台词已改。"}, {"language", "中文"}, {"speakerKind", "narration"}, {"characterId", ""}, {"delivery", QVariantMap{}}};
    require(c.saveDialogueLine(c.dialogueLineSnapshot(line), fields), c.errorMessage());
    require(!speech.previewReady() && !speech.retain("旧预览"), "Stale preview retained"); save(c);
    require(c.closeProject() && c.openProject(path), c.errorMessage());
    require(candidates(c, line).first().toMap().value("generation").toMap() == origin
        && candidates(c, line).first().toMap().value("stale").toBool(), "Reopen lost provenance/staleness");
    require(c.duplicateEpisode(c.currentEpisodeId()), c.errorMessage()); save(c);
    const auto copied = candidates(c, c.dialogueLines().first().toMap().value("id").toString()).first().toMap();
    require(copied.value("generation").toMap() == origin && copied.value("status") == "candidate", "Episode copy lost provenance");
    require(c.closeProject(), c.errorMessage());
    project::ProjectRepository repository; project::ProjectInfo info; QString error;
    require(repository.setLibraryRoot(root, &error) && repository.openProject(path, &info, &error), error); repository.closeProject();
    for (int mode = 0; mode < 4; ++mode) {
        project::ProjectPackageContents contents; contents.media = mode != 1; contents.storyAndScript = mode != 2; contents.creativeBible = mode != 3;
        const auto package = QDir(root).filePath(QString::number(mode) + ".sfpackage"); project::ProjectInfo restored;
        require(project::ProjectPackageService::createPackage(info, package, contents, &error)
            && project::ProjectPackageService::restorePackage(package, root, &restored, &error) && c.openProject(restored.path), error + c.errorMessage());
        if (mode == 2) require(c.dialogueLines().isEmpty(), "Excluded story leaked generated speech");
        else { const auto clip = candidates(c, c.dialogueLines().first().toMap().value("id").toString()).first().toMap();
            require(clip.value("generation").toMap() == origin && clip.value("fileMissing").toBool() == (mode == 1), "Package lost origin/media exclusion"); }
        require(c.closeProject(), c.errorMessage());
    }
    std::cout << "PASS real native generation, explicit retain, provenance/unknown rights, adopted/other-line isolation, cancellation, stale context, retry/rollback, reopen/copy/packages\n";
}
void verifyPreviewIntegrity(const QString& root, const platform::NativeSpeechVoice& voice)
{
    std::atomic_bool stop(false); auto preview = media::generateSpeechPreview(voice, "Local speech integrity test", 0, stop);
    require(preview.error.isEmpty() && !preview.provenance.isEmpty(), preview.error);
    const auto read = media::readSpeechPreview(preview, stop);
    require(read.success && read.pcm != QByteArray(read.pcm.size(), '\0'), read.error);
    QFile f(preview.path); require(f.open(QIODevice::ReadWrite) && f.seek(f.size() - 10) && f.write("changed", 7) == 7, "tamper fixture"); f.close();
    require(!media::readSpeechPreview(preview, stop).success && !media::retainSpeechPreview(root, preview, stop).success, "Tampered preview read/retained");
    QString error;
    for (const auto& bad : {QVariant("0"), QVariant(0.5), QVariant(-11), QVariant(11), QVariant(true)}) {
        auto origin = preview.provenance; origin.insert("rate", bad); require(!project::validateSpeechProvenance(origin, &error), "Bad rate accepted");
    }
    std::cout << "PASS real non-silent preview reading, SHA tampering rejection, strict provenance values\n";
}
void verifyMigration(const QString& root, const platform::NativeSpeechVoice& voice)
{
    project::ProjectController c; require(c.setLibraryRoot(root) && c.createProject("Legacy speech", {}, "series"), c.errorMessage());
    const auto line = addLine(c, "旧对白"); save(c);
    const auto path = c.currentProjectPath(), database = QDir(path).filePath("project.sqlite");
    const auto source = QDir(root).filePath("original.wav"); require(writeSilentWave(source), "wave fixture");
    std::atomic_bool stop(false); const auto imported = media::importDialogueRecording(path, source, stop);
    require(imported.success && c.appendDialogueRecording(c.dialogueAudioSnapshot(line), imported.asset, imported.format, "Original", "Self", "unknown", {}), c.errorMessage());
    require(c.closeProject(), c.errorMessage()); QString original;
    db(database, [&](auto& connection) { original = scalar(connection, "SELECT data_json FROM dialogue_lines"); sql(connection, "DROP TABLE IF EXISTS edit_sequence_history"); sql(connection, "DROP TABLE IF EXISTS edit_sequence_versions"); sql(connection, "DROP TABLE IF EXISTS subtitle_tracks"); sql(connection, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(connection, "PRAGMA user_version=30"); });
    require(c.openProject(path) && c.closeProject(), c.errorMessage());
    db(database, [&](auto& connection) { require(scalar(connection, "PRAGMA user_version") == "64"
        && scalar(connection, "SELECT data_json FROM dialogue_lines") == original, "Migration rewrote legacy data"); });
    require(!QDir(QDir(path).filePath("backups/migrations")).entryList({"before-schema-31-*.sqlite"}, QDir::Files).isEmpty(), "v30 backup missing");
    for (const auto& mutation : {QStringLiteral("json_set(data_json,'$.audioCandidates[0].generation',json('{}'))"),
                                QStringLiteral("json_set(data_json,'$.audioCandidates[0].endFrame',0)")}) {
        db(database, [&](auto& connection) { sql(connection, "DROP TABLE IF EXISTS edit_sequence_history"); sql(connection, "DROP TABLE IF EXISTS edit_sequence_versions"); sql(connection, "DROP TABLE IF EXISTS subtitle_tracks"); sql(connection, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(connection, "PRAGMA user_version=30"); sql(connection, "UPDATE dialogue_lines SET data_json=" + mutation); });
        const auto broken = bytes(database); require(!c.openProject(path) && bytes(database) == broken, "Bad legacy data migrated or rewritten");
        db(database, [&](auto& connection) { QSqlQuery q(connection); q.prepare("UPDATE dialogue_lines SET data_json=?"); q.addBindValue(original); require(q.exec(), q.lastError().text()); });
    }
    require(c.openProject(path), c.errorMessage()); media::SpeechGenerationController speech(&c);
    require(speech.refreshVoices(), speech.message()); waitFor([&] { return !speech.busy(); }); generated(speech, line, voice.id);
    require(speech.retain("New generation"), speech.message()); waitFor([&] { return !speech.busy(); }); require(speech.status() == "completed", speech.message());
    require(c.closeProject(), c.errorMessage());
    db(database, [&](auto& connection) { sql(connection, "DROP TABLE IF EXISTS edit_sequence_history"); sql(connection, "DROP TABLE IF EXISTS edit_sequence_versions"); sql(connection, "DROP TABLE IF EXISTS subtitle_tracks"); sql(connection, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(connection, "PRAGMA user_version=30"); });
    const auto conflict = bytes(database); require(!c.openProject(path) && bytes(database) == conflict, "v30 accepted future generation field");
    std::cout << "PASS schema v30-to-v31 backup/unchanged old JSON and invalid/conflicting data rollback\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir root;
    QCoreApplication::setOrganizationName("SceneForgeTests"); QCoreApplication::setApplicationName("SpeechGenerationTests");
    QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, root.filePath("settings"));
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, root.filePath("system-settings"));
    std::atomic_bool stop(false); const auto available = platform::installedNativeSpeechVoices(stop);
    if (available.voices.isEmpty()) { std::cerr << "SKIP: no supported installed Windows voices: " << available.error.toStdString() << '\n'; return 77; }
    auto voice = available.voices.first(); for (const auto& v : available.voices) if (v.language == "zh-CN") voice = v;
    try { verifyPreviewIntegrity(root.path(), voice); verifyWorkflow(root.path(), voice); verifyMigration(root.path(), voice); return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
