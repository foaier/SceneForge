#include "../src/project/projectcontroller.h"
#include "../src/project/projectpackageservice.h"
#include "../src/project/editsequencecodec.h"

#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonArray>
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
void require(bool ok, const QString& text, std::source_location at = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(at.line()) + ": " + text).toUtf8().toStdString()); }
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
void database(const QString& path, const std::function<void(QSqlDatabase&)>& action)
{
    const auto name = id();
    { auto db = QSqlDatabase::addDatabase("QSQLITE", name); db.setDatabaseName(path); require(db.open(), db.lastError().text()); action(db); db.close(); }
    QSqlDatabase::removeDatabase(name);
}
void sql(QSqlDatabase& db, const QString& statement) { QSqlQuery q(db); require(q.exec(statement), q.lastError().text()); }
QString scalar(QSqlDatabase& db, const QString& statement) { QSqlQuery q(db); require(q.exec(statement) && q.next(), q.lastError().text()); return q.value(0).toString(); }
void write(QSqlDatabase& db, const QString& statement, const QString& text)
{ QSqlQuery q(db); q.prepare(statement); q.addBindValue(text); require(q.exec(), q.lastError().text()); }
struct Fixture {
    QTemporaryDir root; ProjectController c; QString version, path, dbPath, leftId, rightId;
    Fixture() {
        require(c.setLibraryRoot(root.path()) && c.createProject("转场存储", {}, "series"), c.errorMessage());
        version = c.createEditSequence(c.editSequenceSnapshot(), "剪辑", "中文", 25, 1, 320, 180); require(!version.isEmpty(), c.errorMessage());
        auto s = sequence(); SequenceVideoClip left; left.id = leftId = id(); left.source = {id(), QString(64, 'a'), id(), 0};
        left.sourceRate = {25, 1}; left.sourceFrameCount = 100; left.sourceIn = 20; left.sourceOut = 40; left.startFrame = 5;
        auto right = left; right.id = rightId = id(); right.source.assetId = id(); right.sourceIn = 50; right.sourceOut = 70; right.startFrame = 25;
        s.videoTracks[0].clips = {left, right}; s.revisionId = id(); path = c.currentProjectPath(); dbPath = path + "/project.sqlite";
        require(c.closeProject(), c.errorMessage()); ProjectRepository repository; ProjectInfo info; ProjectDraft draft; QString error;
        require(repository.setLibraryRoot(root.path(), &error) && repository.openProject(path, &info, &error) && repository.loadDraft(&draft, &error), error);
        // 仅用于事务与迁移，不把虚构媒体身份作为实际播放证据。
        draft.editSequences = {s}; require(repository.saveDraft(draft, &error), error); repository.closeProject(); require(c.openProject(path), c.errorMessage());
    }
    QVariantMap snapshot() const { return c.editSequenceSnapshot(version); }
    EditSequenceDraft sequence() const {
        EditSequenceDraft result; QString error;
        require(decodeEditSequence(QJsonDocument(QJsonObject::fromVariantMap(snapshot()["sequence"].toMap())).toJson(), &result, &error), error); return result;
    }
    QVariantMap request() const {
        auto values = c.newEditSequenceVideoTransition(snapshot())["values"].toMap();
        values["name"] = "段间叠化"; values["leftClipId"] = leftId; values["rightClipId"] = rightId;
        values["beforeFrames"] = 2; values["afterFrames"] = 3; return values;
    }
    void apply(const QVariantMap& values) {
        const auto base = snapshot(), preview = c.previewEditSequenceVideoTransitions(base, values);
        require(preview["ready"].toBool() && c.applyEditSequenceVideoTransitions(base, values, preview["confirmation"].toString()),
            preview["error"].toString() + c.errorMessage());
    }
};
void transactions()
{
    Fixture f; const auto original = f.sequence(); const auto baseline = f.snapshot(), history = f.c.editSequenceHistory(baseline), values = f.request();
    const auto preview = f.c.previewEditSequenceVideoTransitions(baseline, values); const auto token = preview["confirmation"].toString();
    require(preview["ready"].toBool() && preview["canApply"].toBool() && f.sequence() == original, "preview changed saved content");
    auto changed = values; changed["afterFrames"] = 4;
    require(!f.c.applyEditSequenceVideoTransitions(baseline, changed, token)
        && !f.c.applyEditSequenceVideoTransitions(baseline, values, ""), "unconfirmed transition applied");
    for (const auto* table : {"edit_sequence_versions", "edit_sequence_history"}) {
        database(f.dbPath, [&](auto& db) { sql(db, QString("CREATE TRIGGER transition_failure BEFORE INSERT ON %1 BEGIN SELECT RAISE(ABORT,'test'); END").arg(table)); });
        require(!f.c.applyEditSequenceVideoTransitions(baseline, values, token)
            && f.sequence() == original && f.c.editSequenceHistory(baseline) == history, "save failure changed transition or history");
        database(f.dbPath, [](auto& db) { sql(db, "DROP TRIGGER transition_failure"); });
    }
    require(f.c.applyEditSequenceVideoTransitions(baseline, values, token), f.c.errorMessage()); const auto saved = f.sequence();
    const auto current = f.snapshot(), currentHistory = f.c.editSequenceHistory(current), repeated = f.c.previewEditSequenceVideoTransitions(current, values);
    require(repeated["ready"].toBool() && !repeated["canApply"].toBool()
        && !f.c.applyEditSequenceVideoTransitions(current, values, repeated["confirmation"].toString())
        && f.c.editSequenceHistory(current) == currentHistory, "no-op consumed history");
    require(f.c.undoEditSequence(f.snapshot()) && f.sequence().videoTransitions.isEmpty() && f.c.redoEditSequence(f.snapshot()), f.c.errorMessage());
    ProjectInfo info; ProjectDraft draft; QString error;
    require(f.c.captureEditSequence(f.snapshot(), &info, &draft, &error) && f.c.closeProject() && f.c.openProject(f.path), error + f.c.errorMessage());
    require(f.sequence().videoTransitions == saved.videoTransitions && !f.c.applyEditSequenceVideoTransitions(current, changed, token), "reopen lost transition or accepted stale session");
    require(f.c.closeProject() && ProjectPackageService::createPackage(info, f.root.filePath("transition.sfpackage"), ProjectPackageContents{}, &error), error);
    ProjectInfo restored; require(ProjectPackageService::restorePackage(f.root.filePath("transition.sfpackage"), f.root.path(), &restored, &error)
        && f.c.openProject(restored.path) && f.c.selectEpisode(saved.episodeId) && f.sequence().videoTransitions == saved.videoTransitions, error + f.c.errorMessage());
    std::cout << "PASS transition confirmation, two rollback points, no-op history, undo/redo, reopen/stale and package restore\n";
}
void disabledAndRemoval()
{
    Fixture f; auto values = f.request(); f.apply(values);
    require(f.c.changeEditSequenceClip(f.snapshot(), f.rightId, {{"start", 26}}), f.c.errorMessage());
    auto report = f.c.editSequenceVideoTransitions(f.snapshot());
    require(!report["playbackError"].toString().isEmpty() && !report["transitions"].toList().first().toMap()["available"].toBool(), "broken adjacency hidden from user");
    values["enabled"] = false; f.apply(values); report = f.c.editSequenceVideoTransitions(f.snapshot());
    require(report["playbackError"].toString().isEmpty() && !f.sequence().videoTransitions[0].enabled, "disabled broken transition still blocks playback");
    values["enabled"] = true; require(!f.c.previewEditSequenceVideoTransitions(f.snapshot(), values)["ready"].toBool(), "unfixed transition re-enabled");
    require(f.c.changeEditSequenceClip(f.snapshot(), f.rightId, {{"start", 25}}), f.c.errorMessage()); f.apply(values);
    auto bad = values; bad["enabled"] = 1; require(!f.c.previewEditSequenceVideoTransitions(f.snapshot(), bad)["ready"].toBool(), "nonboolean enabled accepted");
    bad = values; bad["beforeFrames"] = "2"; require(!f.c.previewEditSequenceVideoTransitions(f.snapshot(), bad)["ready"].toBool(), "string accepted as frames");
    f.apply({{"operation", "remove"}, {"id", values["id"]}});
    require(f.sequence().videoTransitions.isEmpty() && f.c.undoEditSequence(f.snapshot()) && f.sequence().videoTransitions.size() == 1, f.c.errorMessage());
    std::cout << "PASS broken endpoint status, disabling/recovery, strict values and removal undo\n";
}
void migration()
{
    Fixture f; const QVariantMap retime{{"clipId", f.leftId}, {"sourceIn", 20}, {"sourceOut", 40}, {"numerator", 2}, {"denominator", 1},
        {"reverse", false}, {"freezeFrame", -1}, {"freezeDuration", 0}};
    const auto baseline = f.snapshot(), preview = f.c.previewEditSequenceVideoRetime(baseline, retime);
    require(preview["ready"].toBool() && f.c.applyEditSequenceVideoRetime(baseline, retime, preview["confirmation"].toString())
        && f.snapshot()["sequence"].toMap()["formatVersion"].toInt() == 18 && f.c.closeProject(), f.c.errorMessage());
    QString current, history;
    database(f.dbPath, [&](auto& db) { current = scalar(db, "SELECT data_json FROM edit_sequence_versions"); history = scalar(db, "SELECT data_json FROM edit_sequence_history"); sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=54"); });
    require(f.c.openProject(f.path), f.c.errorMessage());
    database(f.dbPath, [&](auto& db) { require(scalar(db, "PRAGMA user_version") == "64" && scalar(db, "SELECT data_json FROM edit_sequence_versions") == current
        && scalar(db, "SELECT data_json FROM edit_sequence_history") == history, "migration rewrote legacy bytes"); });
    const auto backups = QDir(f.path + "/backups/migrations").entryList({"before-schema-55-*.sqlite"}, QDir::Files);
    require(backups.size() == 1, "missing v54 backup");
    database(f.path + "/backups/migrations/" + backups[0], [&](auto& db) { require(scalar(db, "PRAGMA user_version") == "54"
        && scalar(db, "SELECT data_json FROM edit_sequence_versions") == current, "migration backup changed"); });
    std::cout << "PASS format18 legacy bytes and v54 backup before schema55 migration\n";
}
void futureFields()
{
    for (int location = 0; location < 3; ++location) {
        Fixture f; f.apply(f.request()); const auto future = f.snapshot()["sequence"].toMap();
        if (location > 0) require(f.c.undoEditSequence(f.snapshot()), f.c.errorMessage());
        require(f.c.closeProject(), f.c.errorMessage());
        database(f.dbPath, [&](auto& db) {
            if (location == 2) {
                auto history = QJsonDocument::fromJson(scalar(db, "SELECT data_json FROM edit_sequence_history").toUtf8()).object();
                QJsonArray old; for (const auto& item : history["entries"].toArray()) if (item.toObject()["sequence"].toObject()["formatVersion"].toInt() < 19) old.append(item);
                history["entries"] = old; history["redoIds"] = QJsonArray{};
                write(db, "UPDATE edit_sequence_history SET data_json=?", QString::fromUtf8(QJsonDocument(history).toJson(QJsonDocument::Compact)));
                auto snapshot = QJsonDocument::fromJson(scalar(db, "SELECT snapshot_json FROM content_history WHERE scope_type='project' LIMIT 1").toUtf8()).object();
                snapshot["editSequences"] = QJsonArray{QJsonObject::fromVariantMap(future)};
                write(db, "UPDATE content_history SET snapshot_json=? WHERE scope_type='project'", QString::fromUtf8(QJsonDocument(snapshot).toJson(QJsonDocument::Compact)));
            } else sql(db, "DELETE FROM content_history WHERE scope_type='project'");
            sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=54");
        });
        const auto before = QDir(f.path + "/backups/migrations").entryList(QDir::Files);
        require(!f.c.openProject(f.path), "old schema accepted future transitions");
        database(f.dbPath, [&](auto& db) { require(scalar(db, "PRAGMA user_version") == "54", "rejected migration wrote schema"); });
        require(QDir(f.path + "/backups/migrations").entryList(QDir::Files) == before, "rejection wrote backup");
    }
    std::cout << "PASS format19 rejected in current/undo/project history before schema54 migration writes\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir settings; QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    try { transactions(); disabledAndRemoval(); migration(); futureFields(); return 0; }
    catch (const std::exception& failure) { std::cerr << failure.what() << '\n'; return 1; }
}
