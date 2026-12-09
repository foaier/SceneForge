#include "../src/project/projectcontroller.h"
#include "../src/project/editsequencehistory.h"
#include "../src/project/projectpackageservice.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonDocument>
#include <QSettings>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QThread>
#include <QUuid>
#include <functional>
#include <iostream>
#include <source_location>
#include <stdexcept>

using namespace sceneforge::project;
namespace {
void require(bool ok, const QString& message, std::source_location at = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(at.line()) + ": " + message).toStdString()); }
void database(const QString& path, const std::function<void(QSqlDatabase&)>& action)
{
    const auto name = QUuid::createUuid().toString();
    { auto db = QSqlDatabase::addDatabase("QSQLITE", name); db.setDatabaseName(path);
      require(db.open(), db.lastError().text()); action(db); db.close(); }
    QSqlDatabase::removeDatabase(name);
}
void sql(QSqlDatabase& db, const QString& text)
{ QSqlQuery query(db); require(query.exec(text), query.lastError().text()); }
QString scalar(QSqlDatabase& db, const QString& text)
{ QSqlQuery query(db); require(query.exec(text) && query.next(), query.lastError().text()); return query.value(0).toString(); }
QByteArray bytes(const QString& path)
{ QFile file(path); require(file.open(QIODevice::ReadOnly), file.errorString()); return file.readAll(); }
struct Fixture {
    QTemporaryDir root;
    ProjectController controller;
    QString version, path, databasePath;
    Fixture() {
        require(controller.setLibraryRoot(root.path()) && controller.createProject("History", {}, "series"), controller.errorMessage());
        version = controller.createEditSequence(controller.editSequenceSnapshot(), "Start", "中文", 25, 1, 320, 180);
        require(!version.isEmpty(), controller.errorMessage()); path = controller.currentProjectPath(); databasePath = QDir(path).filePath("project.sqlite");
    }
    QVariantMap baseline() { return controller.editSequenceSnapshot(version); }
    QVariantMap history() {
        auto value = controller.editSequenceHistory(baseline()); require(value["ready"].toBool(), value["error"].toString()); return value;
    }
    QString name() { return baseline()["sequence"].toMap()["name"].toString(); }
    void rename(const QString& value) { require(controller.renameEditSequence(baseline(), value), controller.errorMessage()); }
};
void branchesAndRollback()
{
    Fixture f; auto& c = f.controller; require(!f.history()["canUndo"].toBool(), "initial version has undo");
    f.rename("A"); f.rename("B");
    const auto bId = f.history()["currentId"].toString(); const auto old = f.baseline();
    require(c.undoEditSequence(old) && f.name() == "A", c.errorMessage());
    require(!c.redoEditSequence(old) && !c.renameEditSequence(old, "stale"), "old window became valid after undo");
    require(c.redoEditSequence(f.baseline()) && f.name() == "B", c.errorMessage());
    require(c.undoEditSequence(f.baseline()), c.errorMessage()); f.rename("C");
    require(!f.history()["canRedo"].toBool() && f.history()["entries"].toList().size() == 4, "branch discarded old snapshots or kept redo");
    const auto diff = c.compareEditSequenceHistory(f.baseline(), bId);
    require(diff["ready"].toBool() && diff["changes"].toList().size() == 1
        && diff["changes"].toList()[0].toMap()["before"] == "C" && diff["changes"].toList()[0].toMap()["after"] == "B", "history diff wrong");
    require(!c.restoreEditSequenceHistory(f.baseline(), bId, false) && f.name() == "C", "unconfirmed restore wrote content");
    require(c.restoreEditSequenceHistory(f.baseline(), bId, true) && f.name() == "B", c.errorMessage());
    require(c.undoEditSequence(f.baseline()) && f.name() == "C", "restore destroyed the pre-restore state");
    for (const auto table : {"edit_sequence_history", "edit_sequence_versions"}) {
        const auto baseline = f.baseline(), history = f.history();
        QString stored;
        database(f.databasePath, [&](auto& db) {
            stored = scalar(db, "SELECT group_concat(data_json,'|') FROM edit_sequence_history");
            sql(db, QString("CREATE TRIGGER history_failure BEFORE %1 ON %2 BEGIN SELECT RAISE(ABORT,'controlled save failure'); END")
                .arg(QString(table) == "edit_sequence_history" ? "UPDATE" : "INSERT", table));
        });
        require(!c.undoEditSequence(baseline) && f.baseline() == baseline && f.history() == history, "failed undo consumed position or changed memory");
        database(f.databasePath, [&](auto& db) {
            require(scalar(db, "SELECT group_concat(data_json,'|') FROM edit_sequence_history") == stored, "failed undo changed stored history");
            sql(db, "DROP TRIGGER history_failure");
        });
        require(c.undoEditSequence(baseline) && c.redoEditSequence(f.baseline()) && f.name() == "C", c.errorMessage());
    }
    require(c.undoEditSequence(f.baseline()) && f.name() == "A", c.errorMessage());
    const auto priorClose = f.baseline(); require(c.closeProject() && c.openProject(f.path), c.errorMessage());
    require(f.history()["canRedo"].toBool() && !c.redoEditSequence(priorClose), "reopen lost redo or accepted old session");
    require(c.redoEditSequence(f.baseline()) && f.name() == "C", c.errorMessage());
    const auto source = f.baseline(); const auto copy = c.copyEditSequence(source, "Independent");
    require(!copy.isEmpty(), c.errorMessage());
    require(!c.editSequenceHistory(c.editSequenceSnapshot(copy))["canUndo"].toBool(), "copy inherited another version's undo cursor");
    require(c.renameEditSequence(c.editSequenceSnapshot(copy), "Copy changed") && c.undoEditSequence(c.editSequenceSnapshot(copy)), c.errorMessage());
    require(f.name() == "C" && c.editSequenceSnapshot(copy)["sequence"].toMap()["name"] == "Independent", "copy undo changed source");
    require(c.compareEditSequenceVersion(f.baseline(), copy)["ready"].toBool(), "independent version diff missing");
    const auto other = c.createEditSequence(c.editSequenceSnapshot(), "Unrelated", "中文", 25, 1, 320, 180);
    require(!c.compareEditSequenceVersion(f.baseline(), other)["ready"].toBool(), "unrelated sequence allowed as version");
    std::cout << "PASS branches, undo/redo, restore, new revision, two transaction failure boundaries, reopen and independent copies\n";
}
void ownershipAndPackages()
{
    Fixture f; auto& c = f.controller; const auto sourceEpisode = c.currentEpisodeId();
    f.rename("Private historical title"); f.rename("Public current title");
    const auto originalHistory = f.history();
    require(c.duplicateEpisode(sourceEpisode), c.errorMessage()); c.retrySave();
    QElapsedTimer saveTimer; saveTimer.start();
    while (c.saveStatus() != "saved" && c.saveStatus() != "failed" && saveTimer.elapsed() < 10000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10); QThread::msleep(2);
    }
    require(c.saveStatus() == "saved", c.errorMessage());
    const auto copyVersion = c.editSequences().first().toMap()["versionId"].toString();
    require(copyVersion != f.version && c.editSequenceHistory(c.editSequenceSnapshot(copyVersion))["entries"].toList().size() == 1,
        "episode copy did not begin independent history");
    require(c.selectEpisode(sourceEpisode), c.errorMessage());
    require(f.history() == originalHistory, "episode copy altered source history");
    ProjectInfo info; ProjectDraft draft; QString error;
    require(c.captureEditSequence(f.baseline(), &info, &draft, &error), error);
    require(c.closeProject(), c.errorMessage());
    for (int mode = 0; mode < 4; ++mode) {
        ProjectPackageContents contents;
        if (mode == 1) contents.versions = false;
        if (mode == 2) contents.storyboard = false;
        if (mode == 3) contents.storyAndScript = false;
        const auto package = f.root.filePath(QString("history-%1.sfpackage").arg(mode)); ProjectInfo restored;
        require(ProjectPackageService::createPackage(info, package, contents, &error)
            && ProjectPackageService::restorePackage(package, f.root.path(), &restored, &error), error);
        if (mode != 0) require(!bytes(QDir(package).filePath("project.sqlite")).contains("Private historical title"),
            "excluded sequence history remains in package database bytes");
        require(c.openProject(restored.path), c.errorMessage());
        database(QDir(restored.path).filePath("project.sqlite"), [&](auto& db) {
            const auto count = scalar(db, "SELECT count(*) FROM edit_sequence_history").toInt();
            require(mode == 0 ? count == 2 : count == 0, "package excluded history leaked or included history lost");
        });
        if (mode == 0) {
            require(c.selectEpisode(sourceEpisode) && c.undoEditSequence(f.baseline()) && f.name() == "Private historical title", c.errorMessage());
        }
        require(c.closeProject(), c.errorMessage());
    }
    require(c.openProject(f.path) && c.selectEpisode(sourceEpisode) && f.name() == "Public current title" && f.history() == originalHistory,
        "restored package undo modified original");
    const auto stale = f.baseline();
    require(c.closeProject(), c.errorMessage());
    require(c.createProject("Another project", {}, "single_short"), c.errorMessage());
    require(!c.undoEditSequence(stale), "cross-project history accepted");
    std::cout << "PASS episode identity, package include/exclude, restored undo, source preservation and cross-project refusal\n";
}
void migrationsAndCorruption()
{
    Fixture f; auto& c = f.controller; f.rename("Saved before upgrade"); require(c.closeProject(), c.errorMessage());
    QString snapshot;
    database(f.databasePath, [&](auto& db) {
        snapshot = scalar(db, "SELECT data_json FROM edit_sequence_versions");
        sql(db, "DROP TABLE edit_sequence_history"); sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=37");
    });
    require(c.openProject(f.path) && f.history()["entries"].toList().size() == 1 && f.name() == "Saved before upgrade", c.errorMessage());
    require(c.closeProject(), c.errorMessage());
    database(f.databasePath, [&](auto& db) {
        require(scalar(db, "PRAGMA user_version") == "64" && scalar(db, "SELECT data_json FROM edit_sequence_versions") == snapshot,
            "migration changed source sequence");
    });
    const auto backups = QDir(QDir(f.path).filePath("backups/migrations")).entryInfoList({"before-schema-38-*.sqlite"}, QDir::Files);
    require(backups.size() == 1, "missing migration backup");
    database(backups[0].absoluteFilePath(), [&](auto& db) {
        require(scalar(db, "PRAGMA user_version") == "37" && !db.tables().contains("edit_sequence_history")
            && scalar(db, "SELECT data_json FROM edit_sequence_versions") == snapshot, "backup failed to preserve old state");
    });
    database(f.databasePath, [](auto& db) { sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=37"); });
    auto before = bytes(f.databasePath);
    require(!c.openProject(f.path) && before == bytes(f.databasePath), "future table conflict modified old database");
    database(f.databasePath, [](auto& db) { sql(db, "DROP TABLE edit_sequence_history"); sql(db, "CREATE VIEW edit_sequence_history AS SELECT 1 AS blocked"); });
    before = bytes(f.databasePath);
    require(!c.openProject(f.path) && before == bytes(f.databasePath), "failed history migration changed old database");
    database(f.databasePath, [](auto& db) { sql(db, "DROP VIEW edit_sequence_history"); });
    database(f.databasePath, [](auto& db) {
        sql(db, "UPDATE edit_sequence_versions SET episode_id='00000000-0000-0000-0000-000000000001',"
            "data_json=json_set(data_json,'$.episodeId','00000000-0000-0000-0000-000000000001')");
    });
    before = bytes(f.databasePath);
    require(!c.openProject(f.path) && before == bytes(f.databasePath), "migration accepted a missing episode owner");
    database(f.databasePath, [&](auto& db) {
        QSqlQuery q(db); q.prepare("UPDATE edit_sequence_versions SET data_json=?,episode_id=json_extract(?, '$.episodeId')");
        q.addBindValue(snapshot); q.addBindValue(snapshot); require(q.exec(), q.lastError().text());
    });
    require(c.openProject(f.path), c.errorMessage()); f.rename("After upgrade"); require(c.closeProject(), c.errorMessage());
    QString history;
    database(f.databasePath, [&](auto& db) { history = scalar(db, "SELECT data_json FROM edit_sequence_history"); });
    for (const auto mutation : {
            "json_set(data_json,'$.currentId','bad')", "json_set(data_json,'$.entries[1].parentId','bad')",
            "json_set(data_json,'$.entries[0].sequence.episodeId','00000000-0000-0000-0000-000000000001')",
            "json_set(data_json,'$.entries[1].sequence.name','wrong current state')", "json_set(data_json,'$.redoIds',json('[false]'))"}) {
        database(f.databasePath, [&](auto& db) { sql(db, QString("UPDATE edit_sequence_history SET data_json=%1").arg(mutation)); });
        before = bytes(f.databasePath);
        require(!c.openProject(f.path) && before == bytes(f.databasePath), "corrupt history loaded or rewritten");
        database(f.databasePath, [&](auto& db) {
            QSqlQuery q(db); q.prepare("UPDATE edit_sequence_history SET data_json=?"); q.addBindValue(history); require(q.exec(), q.lastError().text());
        });
    }
    require(c.openProject(f.path) && c.undoEditSequence(f.baseline()) && f.name() == "Saved before upgrade", c.errorMessage());
    std::cout << "PASS v37 migration, unchanged source, validated backup, failed-create rollback, corrupt pointers/ownership/content rejection\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir settings;
    QCoreApplication::setOrganizationName("SceneForgeSequenceHistoryTests"); QCoreApplication::setApplicationName("History");
    QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    try { branchesAndRollback(); ownershipAndPackages(); migrationsAndCorruption(); }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
    return 0;
}
