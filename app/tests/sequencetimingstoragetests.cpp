#include "../src/project/editsequencecodec.h"
#include "../src/project/projectcontroller.h"
#include "../src/project/projectpackageservice.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QSettings>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QUuid>
#include <functional>
#include <iostream>
#include <source_location>
#include <stdexcept>

using namespace sceneforge::project;
namespace {
void require(bool ok, const QString& error, std::source_location at = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(at.line()) + ": " + error).toStdString()); }
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
QByteArray read(const QString& path)
{ QFile file(path); require(file.open(QIODevice::ReadOnly), file.errorString()); return file.readAll(); }
void database(const QString& path, const std::function<void(QSqlDatabase&)>& action)
{
    const auto name = id();
    { auto db = QSqlDatabase::addDatabase("QSQLITE", name); db.setDatabaseName(path);
      require(db.open(), db.lastError().text()); action(db); db.close(); }
    QSqlDatabase::removeDatabase(name);
}
void sql(QSqlDatabase& db, const QString& text)
{ QSqlQuery q(db); require(q.exec(text), q.lastError().text()); }
QString scalar(QSqlDatabase& db, const QString& text)
{ QSqlQuery q(db); require(q.exec(text) && q.next(), q.lastError().text()); return q.value(0).toString(); }
struct Fixture {
    QTemporaryDir root; ProjectController controller; QString path, version, databasePath;
    Fixture() {
        ProjectRepository repository; ProjectInfo info; ProjectDraft draft; QString error;
        require(repository.setLibraryRoot(root.path(), &error) && repository.createProject("Timing", {}, "series", &info, &error)
            && repository.loadDraft(&draft, &error), error);
        EditSequenceDraft sequence; sequence.sequenceId = id(); sequence.versionId = id(); sequence.revisionId = id();
        sequence.episodeId = draft.episodes[0].id; sequence.name = "Original"; sequence.language = "中文";
        SequenceVideoClip clip; clip.id = id(); clip.source = {id(), QString(64, 'a'), id(), 0};
        clip.sourceFrameCount = 500; clip.sourceIn = 17; clip.sourceOut = 30; clip.startFrame = 1;
        sequence.videoTracks = {{id(), "画面", true, {clip}}}; draft.editSequences = {sequence};
        // 此夹具只证明结构、编辑事务和持久化，不把虚构来源标成可播放。
        require(repository.saveDraft(draft, &error), error); repository.closeProject();
        path = info.path; version = sequence.versionId; databasePath = QDir(path).filePath("project.sqlite");
        require(controller.setLibraryRoot(root.path()) && controller.openProject(path), controller.errorMessage());
    }
    QVariantMap baseline() { return controller.editSequenceSnapshot(version); }
    EditSequenceDraft sequence() {
        EditSequenceDraft result; QString error;
        require(decodeEditSequence(QJsonDocument(QJsonObject::fromVariantMap(baseline()["sequence"].toMap())).toJson(), &result, &error), error);
        return result;
    }
    void rate(int n, int d = 1) {
        require(controller.changeEditSequenceFormat(baseline(), {{"width", 1920}, {"height", 1080},
            {"channels", 2}, {"rateNumerator", n}, {"rateDenominator", d}}, true), controller.errorMessage());
    }
};
void editsAndPersistence()
{
    Fixture f; auto& c = f.controller; const auto source = f.sequence(); const auto clipId = source.videoTracks[0].clips[0].id;
    f.rate(12); auto before = f.sequence(); const auto history = c.editSequenceHistory(f.baseline());
    database(f.databasePath, [](auto& db) { sql(db, "CREATE TRIGGER timing_fail BEFORE INSERT ON edit_sequence_versions BEGIN SELECT RAISE(ABORT,'controlled failure'); END"); });
    require(!c.changeEditSequenceClip(f.baseline(), clipId, {{"start", 3}}) && f.sequence() == before
        && c.editSequenceHistory(f.baseline()) == history, "failed movement changed exact timing/history");
    database(f.databasePath, [](auto& db) { sql(db, "DROP TRIGGER timing_fail"); });
    require(c.changeEditSequenceClip(f.baseline(), clipId, {{"start", 3}}), c.errorMessage());
    const auto moved = f.sequence().videoTracks[0].clips[0];
    require(moved.startFrame == 3 && sequenceVideoFrameCount(moved, {12, 1}) == 7
        && moved.timing->start == sceneforge::media::FrameBoundary{29, 100}, "move lost fractional origin or displayed duration");
    f.rate(50); const auto fifty = f.sequence().videoTracks[0].clips[0];
    require(fifty.startFrame == 15 && sequenceVideoFrameCount(fifty, {50, 1}) == 26, "moved exact boundaries converted incorrectly");
    f.rate(25); const auto restored = f.sequence().videoTracks[0].clips[0];
    require(restored.startFrame == 7 && sequenceVideoFrameCount(restored, {25, 1}) == 13, "return rate drifted after move");
    require(c.changeEditSequenceClip(f.baseline(), clipId, {{"sourceIn", 18}})
        && !f.sequence().videoTracks[0].clips[0].timing && sequenceVideoFrameCount(f.sequence().videoTracks[0].clips[0], {25, 1}) == 12,
        "source trim did not rebuild boundary basis");
    require(c.undoEditSequence(f.baseline()) && f.sequence().videoTracks[0].clips[0] == restored, "undo lost exact anchor");
    const auto copyId = c.copyEditSequence(f.baseline(), "Independent"); require(!copyId.isEmpty(), c.errorMessage());
    const auto copy = c.editSequenceSnapshot(copyId);
    const auto original = f.sequence(); f.rate(12); f.rate(60000, 1001); f.rate(25);
    require(f.sequence().videoTracks == original.videoTracks && c.editSequenceSnapshot(copyId)["sequence"] == copy["sequence"],
        "repeat changes altered source geometry or independent copy");
    const auto saved = f.sequence(); require(c.closeProject() && c.openProject(f.path) && f.sequence() == saved, "reopen lost anchor");
    ProjectInfo info; ProjectDraft draft; QString error;
    require(c.captureEditSequence(f.baseline(), &info, &draft, &error) && c.closeProject(), error);
    ProjectInfo restoredInfo; const auto package = f.root.filePath("timing.sfpackage");
    require(ProjectPackageService::createPackage(info, package, {}, &error)
        && ProjectPackageService::restorePackage(package, f.root.path(), &restoredInfo, &error)
        && c.openProject(restoredInfo.path) && f.sequence() == saved, error + c.errorMessage());
    require(c.undoEditSequence(f.baseline()) && c.redoEditSequence(f.baseline()) && f.sequence().videoTracks == saved.videoTracks,
        "restored package history lost anchor");
    std::cout << "PASS failed movement atomicity, move/trim/undo, independent version, repeated rates, reopen and package with exact anchors\n";
}
void migration()
{
    Fixture f; auto& c = f.controller;
    // 制作合法旧格式 3（单声道，未换帧率），同时保留格式 2 的历史。
    require(c.changeEditSequenceFormat(f.baseline(), {{"width", 1920}, {"height", 1080}, {"channels", 1},
        {"rateNumerator", 25}, {"rateDenominator", 1}}, true) && c.closeProject(), c.errorMessage());
    QString content, history;
    database(f.databasePath, [&](auto& db) {
        sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=39"); content = scalar(db, "SELECT data_json FROM edit_sequence_versions");
        history = scalar(db, "SELECT data_json FROM edit_sequence_history");
    });
    require(c.openProject(f.path) && c.closeProject(), c.errorMessage());
    database(f.databasePath, [&](auto& db) {
        require(scalar(db, "PRAGMA user_version") == "64" && scalar(db, "SELECT data_json FROM edit_sequence_versions") == content
            && scalar(db, "SELECT data_json FROM edit_sequence_history") == history, "timing migration rewrote old JSON");
    });
    const auto backups = QDir(QDir(f.path).filePath("backups/migrations")).entryInfoList({"before-schema-40-*.sqlite"}, QDir::Files);
    require(backups.size() == 1, "timing backup missing");
    database(backups[0].absoluteFilePath(), [&](auto& db) {
        require(scalar(db, "PRAGMA user_version") == "39" && scalar(db, "SELECT data_json FROM edit_sequence_history") == history,
            "timing backup mismatch");
    });
    require(c.openProject(f.path), c.errorMessage()); f.rate(12); require(c.closeProject(), c.errorMessage());
    database(f.databasePath, [](auto& db) { sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=39"); });
    const auto before = read(f.databasePath);
    require(!c.openProject(f.path) && read(f.databasePath) == before, "premature anchor accepted or damaged old database");
    std::cout << "PASS v39 backup, old format 2/3 byte preservation, format 4 rejection before migration\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir config;
    QCoreApplication::setOrganizationName("SceneForgeTimingTests"); QCoreApplication::setApplicationName("Timing");
    QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, config.path());
    try { editsAndPersistence(); migration(); }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
    return 0;
}
