#include "../src/project/projectcontroller.h"
#include "../src/project/projectpackageservice.h"
#include "../src/project/editsequencecodec.h"
#include "../src/project/sequencevideoretimecodec.h"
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
{ if (!ok) throw std::runtime_error((QString::number(at.line()) + ": " + text).toStdString()); }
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
    QTemporaryDir root; ProjectController c; QString version, path, dbPath, clipId;
    Fixture() {
        require(c.setLibraryRoot(root.path()) && c.createProject("变速存储", {}, "series"), c.errorMessage());
        version = c.createEditSequence(c.editSequenceSnapshot(), "剪辑", "中文", 25, 1, 320, 180); require(!version.isEmpty(), c.errorMessage());
        auto s = sequence(); SequenceVideoClip clip; clip.id = clipId = id(); clip.source = {id(), QString(64, 'a'), id(), 0};
        clip.sourceRate = {25, 1}; clip.sourceFrameCount = 100; clip.sourceIn = 10; clip.sourceOut = 90; clip.startFrame = 5;
        s.videoTracks[0].clips = {clip}; s.revisionId = id(); path = c.currentProjectPath(); dbPath = path + "/project.sqlite";
        require(c.closeProject(), c.errorMessage()); ProjectRepository repository; ProjectInfo info; ProjectDraft draft; QString error;
        require(repository.setLibraryRoot(root.path(), &error) && repository.openProject(path, &info, &error) && repository.loadDraft(&draft, &error), error);
        // 该样例只验证持久化，不把虚构素材身份作为真实播放证据。
        draft.editSequences = {s}; require(repository.saveDraft(draft, &error), error); repository.closeProject(); require(c.openProject(path), c.errorMessage());
    }
    QVariantMap snapshot() const { return c.editSequenceSnapshot(version); }
    EditSequenceDraft sequence() const {
        EditSequenceDraft result; QString error; require(decodeEditSequence(QJsonDocument(QJsonObject::fromVariantMap(snapshot()["sequence"].toMap())).toJson(), &result, &error), error); return result;
    }
    QVariantMap request() const {
        return {{"clipId", clipId}, {"sourceIn", 10}, {"sourceOut", 90}, {"numerator", 2}, {"denominator", 1},
            {"reverse", true}, {"freezeFrame", -1}, {"freezeDuration", 0}};
    }
    void apply(const QVariantMap& values) { const auto base = snapshot(), preview = c.previewEditSequenceVideoRetime(base, values);
        require(preview["ready"].toBool() && c.applyEditSequenceVideoRetime(base, values, preview["confirmation"].toString()), c.errorMessage() + preview["error"].toString()); }
};
void transactions()
{
    Fixture f; const auto original = f.sequence(); const auto baseline = f.snapshot(), history = f.c.editSequenceHistory(baseline), values = f.request();
    const auto preview = f.c.previewEditSequenceVideoRetime(baseline, values);
    const auto key = preview["confirmation"].toString();
    require(preview["ready"].toBool() && preview["canApply"].toBool() && f.sequence() == original, "preview changed saved sequence");
    auto changed = values; changed["numerator"] = 3;
    require(!f.c.applyEditSequenceVideoRetime(baseline, changed, key) && !f.c.applyEditSequenceVideoRetime(baseline, values, ""), "unconfirmed retiming applied");
    for (const auto* table : {"edit_sequence_versions", "edit_sequence_history"}) {
        database(f.dbPath, [&](auto& db) { sql(db, QString("CREATE TRIGGER retime_failure BEFORE INSERT ON %1 BEGIN SELECT RAISE(ABORT,'test'); END").arg(table)); });
        require(!f.c.applyEditSequenceVideoRetime(baseline, values, key) && f.sequence() == original && f.c.editSequenceHistory(baseline) == history, "save failure changed content or history");
        database(f.dbPath, [](auto& db) { sql(db, "DROP TRIGGER retime_failure"); });
    }
    require(f.c.applyEditSequenceVideoRetime(baseline, values, key), f.c.errorMessage()); const auto saved = f.sequence();
    const auto savedHistory = f.c.editSequenceHistory(f.snapshot()), repeated = f.c.previewEditSequenceVideoRetime(f.snapshot(), values);
    require(repeated["ready"].toBool() && !repeated["canApply"].toBool()
        && !f.c.applyEditSequenceVideoRetime(f.snapshot(), values, repeated["confirmation"].toString())
        && f.c.editSequenceHistory(f.snapshot()) == savedHistory, "unchanged retiming consumed history");
    require(f.c.undoEditSequence(f.snapshot()) && !f.sequence().videoTracks[0].clips[0].retime.has_value() && f.c.redoEditSequence(f.snapshot()), f.c.errorMessage());
    const auto stale = f.snapshot(); ProjectInfo info; ProjectDraft draft; QString error;
    require(f.c.captureEditSequence(stale, &info, &draft, &error) && f.c.closeProject() && f.c.openProject(f.path), error + f.c.errorMessage());
    require(f.sequence().videoTracks == saved.videoTracks && !f.c.applyEditSequenceVideoRetime(stale, changed, key), "reopen lost retiming or accepted stale window");
    require(f.c.closeProject(), f.c.errorMessage()); ProjectInfo restored;
    require(ProjectPackageService::createPackage(info, f.root.filePath("retiming.sfpackage"), ProjectPackageContents{}, &error)
        && ProjectPackageService::restorePackage(f.root.filePath("retiming.sfpackage"), f.root.path(), &restored, &error), error);
    require(f.c.openProject(restored.path) && f.c.selectEpisode(saved.episodeId) && f.sequence().videoTracks == saved.videoTracks, f.c.errorMessage());
    std::cout << "PASS retiming preview, bound confirmation, two save rollback points, history/reopen/stale and package restore\n";
}
void migration()
{
    Fixture f; const auto baseline = f.snapshot();
    const auto effect = f.c.newEditSequenceVideoEffect(baseline, f.clipId, "transform");
    const QVariantMap values{{"clipId", f.clipId}, {"effects", QVariantList{effect["effect"].toMap()}}};
    const auto preview = f.c.previewEditSequenceVideoEffects(baseline, values);
    require(effect["ready"].toBool() && preview["ready"].toBool()
        && f.c.applyEditSequenceVideoEffects(baseline, values, preview["confirmation"].toString()), f.c.errorMessage());
    require(f.snapshot()["sequence"].toMap()["formatVersion"].toInt() == 17, "legacy effects fixture did not exercise format17");
    require(f.c.closeProject(), f.c.errorMessage()); QString current, history;
    database(f.dbPath, [&](auto& db) { current = scalar(db, "SELECT data_json FROM edit_sequence_versions"); history = scalar(db, "SELECT data_json FROM edit_sequence_history"); sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=53"); });
    require(f.c.openProject(f.path), f.c.errorMessage());
    database(f.dbPath, [&](auto& db) { require(scalar(db, "PRAGMA user_version") == "64" && scalar(db, "SELECT data_json FROM edit_sequence_versions") == current
        && scalar(db, "SELECT data_json FROM edit_sequence_history") == history, "migration rewrote legacy bytes"); });
    const auto backups = QDir(f.path + "/backups/migrations").entryList({"before-schema-54-*.sqlite"}, QDir::Files);
    require(backups.size() == 1, "missing pre-migration backup");
    database(f.path + "/backups/migrations/" + backups[0], [&](auto& db) { require(scalar(db, "PRAGMA user_version") == "53"
        && scalar(db, "SELECT data_json FROM edit_sequence_versions") == current, "backup content changed"); });
    std::cout << "PASS schema53 backup, schema54 migration, unchanged legacy sequence and history bytes\n";
}
void freezeAndEditing()
{
    Fixture f; auto values = f.request(); values["numerator"] = 1; values["reverse"] = false;
    values["freezeFrame"] = 37; values["freezeDuration"] = 75; f.apply(values);
    const auto frozen = f.sequence();
    const auto report = f.c.editSequenceVideoRetime(f.snapshot()); const auto entry = report["clips"].toList().first().toMap();
    require(report["ready"].toBool() && entry["sourceIn"].toLongLong() == 10 && entry["sourceOut"].toLongLong() == 90
        && entry["freezeFrame"].toLongLong() == 37 && entry["durationFrames"].toLongLong() == 75, "freeze editor lost full source selection");
    require(!f.c.changeEditSequenceClip(f.snapshot(), f.clipId, {{"sourceIn", 11}, {"resetWindow", true}})
        && f.sequence() == frozen, "legacy trim silently reset retiming");
    require(f.c.changeEditSequenceClip(f.snapshot(), f.clipId, {{"start", 20}}), f.c.errorMessage());
    require(sequenceVideoSourcePosition(f.sequence().videoTracks[0].clips[0], {25, 1}, 74) == 37, "moving freeze changed source frame");
    const auto moved = f.sequence();
    require(f.c.closeProject() && f.c.openProject(f.path) && f.sequence() == moved, f.c.errorMessage());
    auto bad = values; bad["freezeDuration"] = QStringLiteral("75");
    require(!f.c.previewEditSequenceVideoRetime(f.snapshot(), bad)["ready"].toBool(), "string silently treated as strict integer");
    bad = values; bad["reverse"] = 0;
    require(!f.c.previewEditSequenceVideoRetime(f.snapshot(), bad)["ready"].toBool(), "integer silently treated as boolean");
    require(f.c.undoEditSequence(f.snapshot()) && f.c.undoEditSequence(f.snapshot())
        && !f.sequence().videoTracks[0].clips[0].retime, f.c.errorMessage());
    std::cout << "PASS freeze source selection, legacy edit protection, move/reopen/history and strict controller input\n";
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
                QJsonArray old; for (const auto& item : history["entries"].toArray()) if (item.toObject()["sequence"].toObject()["formatVersion"].toInt() < 18) old.append(item);
                history["entries"] = old; history["redoIds"] = QJsonArray{};
                write(db, "UPDATE edit_sequence_history SET data_json=?", QString::fromUtf8(QJsonDocument(history).toJson(QJsonDocument::Compact)));
                auto snapshot = QJsonDocument::fromJson(scalar(db, "SELECT snapshot_json FROM content_history WHERE scope_type='project' LIMIT 1").toUtf8()).object();
                snapshot["editSequences"] = QJsonArray{QJsonObject::fromVariantMap(future)};
                write(db, "UPDATE content_history SET snapshot_json=? WHERE scope_type='project'", QString::fromUtf8(QJsonDocument(snapshot).toJson(QJsonDocument::Compact)));
            } else sql(db, "DELETE FROM content_history WHERE scope_type='project'");
            sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=53");
        });
        const auto before = QDir(f.path + "/backups/migrations").entryList(QDir::Files);
        require(!f.c.openProject(f.path), "old schema accepted future retiming fields");
        database(f.dbPath, [&](auto& db) { require(scalar(db, "PRAGMA user_version") == "53", "rejected migration modified schema"); });
        require(QDir(f.path + "/backups/migrations").entryList(QDir::Files) == before, "rejection wrote a migration backup");
    }
    std::cout << "PASS future retiming rejected in current/undo/project history before migration writes\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir settings; QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    try { transactions(); freezeAndEditing(); migration(); futureFields(); return 0; }
    catch (const std::exception& failure) { std::cerr << failure.what() << '\n'; return 1; }
}
