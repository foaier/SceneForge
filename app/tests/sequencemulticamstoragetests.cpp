#include "../src/project/projectcontroller.h"
#include "../src/project/projectpackageservice.h"
#include "../src/project/editsequencecodec.h"
#include "../src/project/sequencemulticamplan.h"
#include "../src/project/sequencemulticam.h"
#include "../src/project/sequencesyncplan.h"
#include <QCoreApplication>
#include <QJsonArray>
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

using namespace sceneforge;
using namespace sceneforge::project;
namespace {
void require(bool ok, const QString& text, std::source_location at = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(at.line()) + ": " + text).toStdString()); }
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
void database(const QString& path, const std::function<void(QSqlDatabase&)>& action)
{
    const auto name = id();
    { auto db = QSqlDatabase::addDatabase("QSQLITE", name); db.setDatabaseName(path); require(db.open(), db.lastError().text()); action(db); db.close(); }
    QSqlDatabase::removeDatabase(name);
}
void sql(QSqlDatabase& db, const QString& text) { QSqlQuery q(db); require(q.exec(text), q.lastError().text()); }
QString scalar(QSqlDatabase& db, const QString& text) { QSqlQuery q(db); require(q.exec(text) && q.next(), q.lastError().text()); return q.value(0).toString(); }
void write(QSqlDatabase& db, const QString& statement, const QString& text)
{ QSqlQuery q(db); q.prepare(statement); q.addBindValue(text); require(q.exec(), q.lastError().text()); }
struct Fixture {
    QTemporaryDir root; ProjectController c; QString version, path, dbPath;
    Fixture() {
        require(c.setLibraryRoot(root.path()) && c.createProject("多机位存储", {}, "series"), c.errorMessage());
        version = c.createEditSequence(c.editSequenceSnapshot(), "剪辑", "中文", 25, 1, 320, 180); require(!version.isEmpty(), c.errorMessage());
        auto s = sequence(); s.videoTracks.clear(); s.audioTracks.clear(); QStringList ids;
        for (int index = 0; index < 5; ++index) {
            SequenceVideoClip v; v.id = id(); v.source = {id(), QString(64, 'a'), id(), 0}; v.sourceRate = {25, 1};
            v.sourceFrameCount = 300; v.sourceIn = 5; v.sourceOut = 205; v.startFrame = 3; ids.append(v.id);
            s.videoTracks.append({id(), QStringLiteral("机位 %1").arg(index + 1), true, {v}});
        }
        SequenceAudioClip a; a.id = id(); a.source = {id(), QString(64, 'b'), id(), 0}; a.sourceSampleCount = 480000;
        a.sourceIn = 4800; a.sourceOut = 388800; a.startSample = 5760; s.audioTracks.append({id(), "声音", false, {a}});
        ids.append(a.id); SequenceSyncPlan sync; QString error;
        require(planSequenceSynchronization(s, {"create", {}, "同步", a.id, ids}, &sync, &error), error);
        path = c.currentProjectPath(); dbPath = path + "/project.sqlite";
        require(c.closeProject(), c.errorMessage());
        ProjectRepository repository; ProjectInfo info; ProjectDraft draft;
        require(repository.setLibraryRoot(root.path(), &error) && repository.openProject(path, &info, &error)
            && repository.loadDraft(&draft, &error), error);
        // 存储夹具只验证编辑事务，未登记的虚构来源不作为实际播放证据。
        sync.sequence.revisionId = id(); draft.editSequences = {sync.sequence};
        require(repository.saveDraft(draft, &error), error); repository.closeProject();
        require(c.openProject(path), c.errorMessage());
    }
    QVariantMap snapshot() const { return c.editSequenceSnapshot(version); }
    EditSequenceDraft sequence() const {
        EditSequenceDraft s; QString error;
        require(decodeEditSequence(QJsonDocument(QJsonObject::fromVariantMap(snapshot()["sequence"].toMap())).toJson(), &s, &error), error); return s;
    }
    QVariantMap request() const {
        const auto s = sequence(); QStringList cameras; for (const auto& track : s.videoTracks) cameras.append(track.clips[0].id);
        return {{"operation", "create"}, {"groupId", ""}, {"name", "五路现场"}, {"syncGroupId", s.syncGroups[0].id},
            {"audioId", s.audioTracks[0].clips[0].id}, {"cameraIds", cameras}, {"cameraId", ""}, {"firstFrame", "0"}, {"endFrame", "0"}};
    }
    void create() { const auto baseline = snapshot(), values = request(), preview = c.previewEditSequenceMulticam(baseline, values);
        require(preview["ready"].toBool(), preview["error"].toString()); require(c.applyEditSequenceMulticam(baseline, values, preview["confirmation"].toString()), c.errorMessage()); }
};
void confirmationAndPersistence()
{
    Fixture f; const auto original = f.sequence(); const auto baseline = f.snapshot(), values = f.request();
    const auto history = f.c.editSequenceHistory(baseline); const auto preview = f.c.previewEditSequenceMulticam(baseline, values);
    require(preview["ready"].toBool() && preview["canApply"].toBool() && f.sequence() == original && f.c.editSequenceHistory(baseline) == history, "preview mutated state");
    const auto key = preview["confirmation"].toString(); auto changed = values; changed["name"] = "different";
    require(!f.c.applyEditSequenceMulticam(baseline, values, {}) && !f.c.applyEditSequenceMulticam(baseline, changed, key), "unconfirmed/changed request committed");
    changed = values; changed["firstFrame"] = 0; require(!f.c.previewEditSequenceMulticam(baseline, changed)["ready"].toBool(), "wrong numeric type accepted");
    changed = values; changed["cameraIds"] = QVariantList{3}; require(!f.c.previewEditSequenceMulticam(baseline, changed)["ready"].toBool(), "wrong camera type accepted");
    for (const auto* table : {"edit_sequence_versions", "edit_sequence_history"}) {
        database(f.dbPath, [&](auto& db) { sql(db, QString("CREATE TRIGGER multicam_failure BEFORE INSERT ON %1 BEGIN SELECT RAISE(ABORT,'test'); END").arg(table)); });
        require(!f.c.applyEditSequenceMulticam(baseline, values, key) && f.sequence() == original && f.c.editSequenceHistory(baseline) == history, "failed save consumed history or changed content");
        database(f.dbPath, [](auto& db) { sql(db, "DROP TRIGGER multicam_failure"); });
    }
    require(f.c.applyEditSequenceMulticam(baseline, values, key), f.c.errorMessage()); const auto saved = f.sequence();
    const auto report = f.c.editSequenceMulticam(f.snapshot());
    require(report["ready"].toBool() && report["cameras"].toList().size() == 5 && report["groups"].toList()[0].toMap()["ready"].toBool(), "report did not distinguish raw cameras and output");
    require(f.c.undoEditSequence(f.snapshot()) && f.sequence().multicamGroups.isEmpty() && f.c.redoEditSequence(f.snapshot())
        && f.sequence().multicamGroups == saved.multicamGroups, f.c.errorMessage());
    auto edit = values; edit["operation"] = "select"; edit["groupId"] = saved.multicamGroups[0].id;
    edit["name"] = ""; edit["syncGroupId"] = ""; edit["audioId"] = ""; edit["cameraIds"] = QStringList{};
    edit["cameraId"] = saved.multicamGroups[0].cameraIds[4]; edit["firstFrame"] = "20"; edit["endFrame"] = "80";
    auto before = f.snapshot(); auto impact = f.c.previewEditSequenceMulticam(before, edit);
    require(f.c.applyEditSequenceMulticam(before, edit, impact["confirmation"].toString()), f.c.errorMessage());
    const auto cut = f.sequence(); require(cut.videoTracks.last().clips.size() == 3, "selection not stored");
    const auto stale = f.snapshot(); impact = f.c.previewEditSequenceMulticam(stale, edit);
    ProjectInfo info; ProjectDraft draft; QString error; require(f.c.captureEditSequence(stale, &info, &draft, &error), error);
    require(f.c.closeProject() && f.c.openProject(f.path) && f.sequence() == cut, f.c.errorMessage());
    require(!f.c.applyEditSequenceMulticam(stale, edit, impact["confirmation"].toString()), "old session applied");
    require(f.c.closeProject(), f.c.errorMessage()); ProjectInfo restored;
    require(ProjectPackageService::createPackage(info, f.root.filePath("multicam.sfpackage"), ProjectPackageContents{}, &error)
        && ProjectPackageService::restorePackage(f.root.filePath("multicam.sfpackage"), f.root.path(), &restored, &error), error);
    require(f.c.openProject(restored.path) && f.c.selectEpisode(cut.episodeId) && f.sequence() == cut, f.c.errorMessage());
    std::cout << "PASS typed confirmation, two atomic save failures, undo/redo, selection storage, stale session and package restore\n";
}
void migrationAndLegacyBytes()
{
    Fixture f; require(f.c.closeProject(), f.c.errorMessage()); QString content, history;
    database(f.dbPath, [&](auto& db) {
        content = scalar(db, "SELECT data_json FROM edit_sequence_versions"); history = scalar(db, "SELECT data_json FROM edit_sequence_history");
        sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=51");
    });
    require(f.c.openProject(f.path), f.c.errorMessage());
    database(f.dbPath, [&](auto& db) { require(scalar(db, "PRAGMA user_version") == "64"
        && scalar(db, "SELECT data_json FROM edit_sequence_versions") == content && scalar(db, "SELECT data_json FROM edit_sequence_history") == history, "migration rewrote old bytes"); });
    const auto backups = QDir(f.path + "/backups/migrations").entryList({"before-schema-52-*.sqlite"}, QDir::Files);
    require(backups.size() == 1, "migration backup missing");
    database(f.path + "/backups/migrations/" + backups[0], [&](auto& db) { require(scalar(db, "PRAGMA user_version") == "51"
        && scalar(db, "SELECT data_json FROM edit_sequence_versions") == content, "backup did not retain original"); });
    std::cout << "PASS schema51 backup, schema52 migration and legacy sequence/history byte preservation\n";
}
void futureFieldsRejected()
{
    // 分别只把未来字段留在当前内容、撤销分支或作品历史，不能只检查当前剪辑。
    for (int location = 0; location < 3; ++location) {
        Fixture f; f.create(); const auto future = f.snapshot()["sequence"].toMap();
        if (location > 0) require(f.c.undoEditSequence(f.snapshot()), f.c.errorMessage());
        require(f.c.closeProject(), f.c.errorMessage());
        database(f.dbPath, [&](auto& db) {
            if (location == 2) {
                // 恢复为仅含旧格式的独立剪辑历史，把唯一未来数据放入作品快照。
                auto history = QJsonDocument::fromJson(scalar(db, "SELECT data_json FROM edit_sequence_history").toUtf8()).object();
                auto entries = history["entries"].toArray(); QJsonArray old;
                for (const auto& entry : entries) if (entry.toObject()["sequence"].toObject()["formatVersion"].toInt() < 16) old.append(entry);
                history["entries"] = old; history["redoIds"] = QJsonArray{};
                write(db, "UPDATE edit_sequence_history SET data_json=?", QString::fromUtf8(QJsonDocument(history).toJson(QJsonDocument::Compact)));
                const auto existing = scalar(db, "SELECT count(*) FROM content_history WHERE scope_type='project'").toInt();
                require(existing > 0, "missing project history fixture");
                auto snapshot = QJsonDocument::fromJson(scalar(db, "SELECT snapshot_json FROM content_history WHERE scope_type='project' LIMIT 1").toUtf8()).object();
                snapshot["editSequences"] = QJsonArray{QJsonObject::fromVariantMap(future)};
                write(db, "UPDATE content_history SET snapshot_json=? WHERE scope_type='project'", QString::fromUtf8(QJsonDocument(snapshot).toJson(QJsonDocument::Compact)));
            } else sql(db, "DELETE FROM content_history WHERE scope_type='project'");
            sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=51");
        });
        const auto before = QDir(f.path + "/backups/migrations").entryList(QDir::Files);
        require(!f.c.openProject(f.path), "schema51 accepted future multicam fields");
        database(f.dbPath, [&](auto& db) { require(scalar(db, "PRAGMA user_version") == "51", "rejected migration advanced schema"); });
        require(QDir(f.path + "/backups/migrations").entryList(QDir::Files) == before, "rejected migration wrote backup before prevalidation");
    }
    std::cout << "PASS premature format16 rejected in current sequence, undo branch and project history before migration writes\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir settings;
    QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    try { confirmationAndPersistence(); migrationAndLegacyBytes(); futureFieldsRejected(); return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
