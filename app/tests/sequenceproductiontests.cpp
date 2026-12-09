#include "../src/project/projectcontroller.h"
#include "../src/project/sequenceproduction.h"
#include "../src/project/editsequencecodec.h"
#include "../src/project/editsequencestructure.h"
#include "../src/project/editsequencestore.h"
#include "../src/project/projectpackageservice.h"
#include "../src/project/sequencesubtitles.h"
#include <QCoreApplication>
#include <QElapsedTimer>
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
void require(bool ok, const QString& message, std::source_location at = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(at.line()) + ": " + message).toStdString()); }
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
void database(const QString& path, const std::function<void(QSqlDatabase&)>& action) {
    const auto name = id();
    { auto db = QSqlDatabase::addDatabase("QSQLITE", name); db.setDatabaseName(path); require(db.open(), db.lastError().text()); action(db); db.close(); }
    QSqlDatabase::removeDatabase(name);
}
void sql(QSqlDatabase& db, const QString& text) { QSqlQuery q(db); require(q.exec(text), q.lastError().text()); }
QString scalar(QSqlDatabase& db, const QString& text) { QSqlQuery q(db); require(q.exec(text) && q.next(), q.lastError().text()); return q.value(0).toString(); }
QVariantMap values(const QString& target, const QString& status, const QStringList& materials = {}, const QString& note = {})
{ return {{"operation", "save"}, {"targetKey", target}, {"status", status}, {"replacementKeys", materials}, {"note", note}}; }
QVariantMap removeValues() { auto result = values({}, {}); result["operation"] = "remove"; return result; }
struct Fixture {
    ProjectDraft draft;
    EditSequenceDraft sequence;
    QString sceneId = id(), shotId = id(), mediaId = id(), visualId = id(), referenceId = id();
    Fixture() {
        sequence.sequenceId = id(); sequence.versionId = id(); sequence.revisionId = id(); sequence.episodeId = id();
        sequence.name = "制作状态"; sequence.language = "中文"; sequence.frameRate = {25, 1};
        EpisodeDraft episode; episode.id = sequence.episodeId; episode.title = "第一集";
        SceneDraft scene; scene.id = sceneId; scene.title = "车站"; episode.scenes = {scene};
        ShotDraft shot; shot.id = shotId; shot.sceneId = sceneId; shot.title = "进站"; episode.shots = {shot};
        VisualReferenceDraft reference; reference.id = referenceId; reference.title = "画面替代";
        reference.assets = {QVariantMap{{"id", visualId}, {"source", "参考图"}, {"sha256", QString(64, 'b')}, {"rightsStatus", "unknown"}}};
        episode.visualReferences = {reference}; draft.episodes = {episode};
        MediaAssetDraft media; media.id = mediaId; media.sourceName = "替代视频"; media.sha256 = QString(64, 'a'); media.mediaType = "video"; draft.mediaAssets = {media};
    }
    QString target(const QString& kind) const { return sequence.episodeId + '/' + kind + '/' + (kind == "scene" ? sceneId : shotId); }
    QStringList materials() const { return {"media//" + mediaId, "visual/" + referenceId + '/' + visualId}; }
};
void recordsAndValidation() {
    Fixture f; EditSequenceDraft result; QString error; QStringList notices;
    const auto before = f.sequence;
    require(planSequenceProduction(f.draft, before, {}, values(f.target("shot"), "needs_shot", f.materials(), "补拍入站特写"), &result, &notices, &error), error);
    require(before == f.sequence && result.productionRecords.size() == 1 && result.videoTracks.isEmpty(), "status changed timeline or original");
    require(sequenceTimelineDigest(before) == sequenceTimelineDigest(result), "status invalidated subtitle timing");
    auto report = sequenceProductionReport(f.draft, result);
    require(report["needsShot"].toInt() == 1 && report["needsReview"].toInt() == 0, "new status invalid");
    auto record = result.productionRecords[0]; const auto saved = result;
    require(planSequenceProduction(f.draft, result, {}, values(f.target("scene"), "complete"), &result, &notices, &error), error);
    report = sequenceProductionReport(f.draft, result);
    require(report["completed"].toInt() == 1 && report["needsShot"].toInt() == 1, "scene completion implicitly completed shot");
    const auto preserved = result;
    for (const auto& bad : {values(f.target("shot"), "wrong"), values(f.target("shot"), "needs_shot", {"missing"})})
        require(!planSequenceProduction(f.draft, saved, record.id, bad, &result, &notices, &error) && result == preserved, "invalid state changed output");
    result = preserved;
    require(!planSequenceProduction(f.draft, preserved, {}, values(f.target("shot"), "complete"), &result, &notices, &error) && result == preserved, "duplicate target changed output");
    auto invalid = values(f.target("shot"), "complete"); invalid["note"] = 7;
    require(!planSequenceProduction(f.draft, saved, record.id, invalid, &result, &notices, &error) && result == preserved, "nontext accepted");
    invalid = values(f.target("shot"), "needs_shot", {f.materials()[0], f.materials()[0]});
    require(!planSequenceProduction(f.draft, saved, record.id, invalid, &result, &notices, &error), "duplicate replacement accepted");
    QByteArray bytes; require(encodeEditSequence(preserved, &bytes, &error), error); EditSequenceDraft parsed;
    require(decodeEditSequence(bytes, &parsed, &error) && parsed == preserved, error);
    auto json = QJsonDocument::fromJson(bytes).object(); require(json["formatVersion"] == 15, "wrong format");
    json["formatVersion"] = 14; require(!decodeEditSequence(QJsonDocument(json).toJson(), &parsed, &error) && parsed == preserved, "legacy accepted future fields");
    json["formatVersion"] = 15; auto rows = json["productionRecords"].toArray(); auto row = rows[0].toObject(); row["replacements"] = "wrong"; rows[0] = row; json["productionRecords"] = rows;
    require(!decodeEditSequence(QJsonDocument(json).toJson(), &parsed, &error) && parsed == preserved, "malformed replacements accepted");
    auto collision = preserved; collision.productionRecords[0].id = collision.versionId;
    require(!validateEditSequence(collision, &error), "record identity collision accepted");
    std::cout << "PASS independent scene/shot states, alternative registrations, unchanged timeline/subtitle mapping and strict atomic codec\n";
}
void changesMissingAndCopies() {
    Fixture f; QString error; QStringList notices; EditSequenceDraft saved;
    require(planSequenceProduction(f.draft, f.sequence, {}, values(f.target("shot"), "complete", f.materials()), &saved, &notices, &error), error);
    const auto record = saved.productionRecords[0];
    auto changed = f.draft; changed.episodes[0].shots[0].description = "重新构图";
    require(sequenceProductionReport(changed, saved)["completed"].toInt() == 0 && sequenceProductionReport(changed, saved)["needsReview"].toInt() == 1, "changed shot remained accepted");
    auto changedSequence = saved; changedSequence.width = 1080;
    require(sequenceProductionReport(f.draft, changedSequence)["needsReview"].toInt() == 1, "timeline format change not reviewed");
    changedSequence = saved; changedSequence.annotations = {{id(), "todo", "待办", "", {0, 1}, false}};
    require(sequenceProductionReport(f.draft, changedSequence)["completed"].toInt() == 1, "annotation invalidated completion");
    changed = f.draft; changed.mediaAssets[0].sha256 = QString(64, 'c');
    require(sequenceProductionReport(changed, saved)["needsReview"].toInt() == 1, "changed replacement not detected");
    changed.mediaAssets.clear(); changed.episodes[0].visualReferences.clear();
    require(sequenceProductionReport(changed, saved)["records"].toList()[0].toMap()["replacements"].toList()[0].toMap()["state"] == "missing", "missing material lost");
    EditSequenceDraft result;
    require(planSequenceProduction(changed, saved, record.id, values(f.target("shot"), "needs_shot", f.materials()), &result, &notices, &error), error);
    require(result.productionRecords[0].replacements == record.replacements, "missing records silently removed");
    require(planSequenceProduction(changed, result, record.id, values(f.target("shot"), "needs_shot"), &result, &notices, &error) && result.productionRecords[0].replacements.isEmpty(), error);
    changed.episodes[0].shots[0].id = id();
    require(sequenceProductionReport(changed, saved)["records"].toList()[0].toMap()["missing"].toBool(), "same-name shot replaced identity");
    require(!planSequenceProduction(changed, saved, record.id, values(f.target("shot"), "complete"), &result, &notices, &error), "missing shot confirmed complete");
    require(planSequenceProduction(changed, saved, record.id, values(f.target("shot"), "needs_shot", {}, "原镜头删除，待补"), &result, &notices, &error), error);
    require(planSequenceProduction(changed, result, record.id, removeValues(), &result, &notices, &error) && result.productionRecords.isEmpty(), error);
    EditSequenceDraft copy; require(forkEditSequenceVersion(saved, "独立版", &copy, &error), error);
    require(sequenceProductionReport(f.draft, copy)["completed"].toInt() == 1, "independent unchanged version lost state");
    require(planSequenceProduction(f.draft, copy, record.id, values(f.target("shot"), "needs_shot"), &copy, &notices, &error)
        && saved.productionRecords[0].status == "complete", "copy shared status");
    changed = f.draft; const auto newEpisode = id(), newShot = id(), newReference = id(); changed.editSequences = {saved};
    copyEpisodeEditSequences(&changed, saved.episodeId, newEpisode, {{f.shotId, newShot}}, {}, {}, {}, {}, {}, {{f.referenceId, newReference}});
    const auto copied = changed.editSequences[1].productionRecords[0];
    require(copied.id != record.id && copied.episodeId == newEpisode && copied.targetId == newShot && copied.replacements[1].referenceId == newReference
        && copied.basisDigest == QString(64, '0'), "episode copy inherited completion or foreign identity");
    changed = f.draft; EpisodeDraft moved; moved.id = id(); moved.title = "第二集"; moved.shots = changed.episodes[0].shots;
    changed.episodes[0].shots.clear(); changed.episodes.append(moved);
    auto report = sequenceProductionReport(changed, saved); auto movedRecord = report["records"].toList()[0].toMap();
    require(!movedRecord["missing"].toBool() && movedRecord["needsReview"].toBool(), "moved stable source falsely missing");
    require(planSequenceProduction(changed, saved, record.id, values(f.target("shot"), "complete", f.materials()), &result, &notices, &error)
        && result.productionRecords[0].episodeId == moved.id && sequenceProductionReport(changed, result)["completed"].toInt() == 1, error);
    std::cout << "PASS changed/missing source and materials, stable moved identities, explicit removal, independent versions and episode remapping\n";
}
void transactionsMigrationAndPackages() {
    QTemporaryDir root; ProjectController c; QString error;
    require(c.setLibraryRoot(root.path()) && c.createProject("制作状态事务", {}, "series") && c.createScene(), c.errorMessage());
    const auto scene = c.scenes().last().toMap()["id"].toString();
    require(c.createShot(scene), c.errorMessage()); const auto shot = c.shots().last().toMap()["id"].toString();
    const auto version = c.createEditSequence(c.editSequenceSnapshot(), "剪辑", "中文", 25, 1, 320, 180); require(!version.isEmpty(), c.errorMessage());
    const auto snapshot = [&] { return c.editSequenceSnapshot(version); };
    const auto sequence = [&] { EditSequenceDraft s; require(decodeEditSequence(QJsonDocument(QJsonObject::fromVariantMap(snapshot()["sequence"].toMap())).toJson(), &s, &error), error); return s; };
    const auto original = sequence(); const auto path = c.currentProjectPath(), dbPath = path + "/project.sqlite";
    require(c.closeProject(), c.errorMessage()); QString legacy, history;
    database(dbPath, [&](auto& db) { legacy = scalar(db, "SELECT data_json FROM edit_sequence_versions"); history = scalar(db, "SELECT data_json FROM edit_sequence_history"); sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=50"); });
    require(c.openProject(path), c.errorMessage());
    database(dbPath, [&](auto& db) { require(scalar(db, "PRAGMA user_version") == "64" && scalar(db, "SELECT data_json FROM edit_sequence_versions") == legacy
        && scalar(db, "SELECT data_json FROM edit_sequence_history") == history, "migration rewrote old snapshots"); });
    require(QDir(path + "/backups/migrations").entryList({"before-schema-51-*.sqlite"}, QDir::Files).size() == 1, "backup absent");
    const auto request = values(original.episodeId + "/shot/" + shot, "complete", {}, "核对镜头节奏");
    const auto initialHistory = c.editSequenceHistory(snapshot()); auto baseline = snapshot(); auto preview = c.previewEditSequenceProduction(baseline, {}, request);
    require(preview["ready"].toBool() && preview["canApply"].toBool() && sequence() == original && c.editSequenceHistory(snapshot()) == initialHistory, "preview mutated content");
    auto changed = request; changed["note"] = "不同说明"; const auto key = preview["confirmation"].toString();
    require(!c.applyEditSequenceProduction(baseline, {}, request, {}) && !c.applyEditSequenceProduction(baseline, {}, changed, key), "missing/request-mismatched confirmation accepted");
    for (const auto* table : {"edit_sequence_versions", "edit_sequence_history"}) {
        database(dbPath, [&](auto& db) { sql(db, QString("CREATE TRIGGER production_failure BEFORE INSERT ON %1 BEGIN SELECT RAISE(ABORT,'test'); END").arg(table)); });
        require(!c.applyEditSequenceProduction(baseline, {}, request, key) && sequence() == original && c.editSequenceHistory(snapshot()) == initialHistory, "transaction failure consumed history");
        database(dbPath, [](auto& db) { sql(db, "DROP TRIGGER production_failure"); });
    }
    require(c.applyEditSequenceProduction(baseline, {}, request, key), c.errorMessage()); const auto saved = sequence();
    require(c.undoEditSequence(snapshot()) && sequence().productionRecords.isEmpty() && c.redoEditSequence(snapshot()) && sequence().productionRecords == saved.productionRecords, c.errorMessage());
    baseline = snapshot(); preview = c.previewEditSequenceProduction(baseline, saved.productionRecords[0].id, removeValues());
    require(c.closeProject() && c.openProject(path) && sequence().productionRecords == saved.productionRecords, c.errorMessage());
    require(!c.applyEditSequenceProduction(baseline, saved.productionRecords[0].id, removeValues(), preview["confirmation"].toString()), "stale reopened request accepted");
    require(c.updateShot(shot, "新镜头名", "内容改变"), c.errorMessage());
    require(c.editSequenceProduction(snapshot())["needsReview"].toInt() == 1, "changed production source not reviewed");
    ProjectInfo info; ProjectDraft draft; require(c.captureEditSequence(snapshot(), &info, &draft, &error), error);
    const auto sourceEpisode = c.currentEpisodeId(); require(c.duplicateEpisode(sourceEpisode), c.errorMessage());
    QElapsedTimer timer; timer.start(); while (c.saveStatus() != "saved" && c.saveStatus() != "failed" && timer.elapsed() < 10000) QCoreApplication::processEvents();
    require(c.saveStatus() == "saved", c.errorMessage());
    const auto copiedVersion = c.editSequences()[0].toMap()["versionId"].toString();
    require(c.editSequenceProduction(c.editSequenceSnapshot(copiedVersion))["needsReview"].toInt() == 1, "episode inherited completion acceptance");
    require(c.selectEpisode(sourceEpisode) && c.closeProject(), c.errorMessage()); ProjectInfo restored;
    require(ProjectPackageService::createPackage(info, root.filePath("production.sfpackage"), ProjectPackageContents{}, &error)
        && ProjectPackageService::restorePackage(root.filePath("production.sfpackage"), root.path(), &restored, &error), error);
    require(c.openProject(restored.path) && c.selectEpisode(sourceEpisode) && sequence().productionRecords == saved.productionRecords, c.errorMessage());
    require(c.closeProject(), c.errorMessage()); const auto restoredDb = restored.path + "/project.sqlite";
    database(restoredDb, [&](auto& db) { sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=50"); });
    require(!c.openProject(restored.path), "old schema accepted production future fields");
    database(restoredDb, [&](auto& db) { require(scalar(db, "PRAGMA user_version") == "50", "failed migration changed schema"); });
    std::cout << "PASS backup/strict migration, preview confirmation, two transaction rollback points, history, reopen, episode and package\n";
}
void packageHistoryExclusion() {
    Fixture f; QString error; QStringList notices; EditSequenceDraft saved;
    require(planSequenceProduction(f.draft, f.sequence, {}, values(f.target("shot"), "needs_shot", {f.materials()[1]}), &saved, &notices, &error), error);
    QByteArray bytes; require(encodeEditSequence(saved, &bytes, &error), error);
    QTemporaryDir root;
    database(root.filePath("package.sqlite"), [&](auto& db) {
        require(createEditSequenceTable(db, &error), error);
        sql(db, "CREATE TABLE content_history(scope_type TEXT,snapshot_json TEXT)");
        sql(db, "CREATE TABLE edit_sequence_history(data_json TEXT)");
        for (int location = 0; location < 3; ++location) {
            sql(db, "DELETE FROM edit_sequence_versions"); sql(db, "DELETE FROM content_history"); sql(db, "DELETE FROM edit_sequence_history");
            require(saveEditSequences(db, {location == 0 ? saved : f.sequence}, &error), error);
            QSqlQuery insert(db);
            if (location == 1) {
                insert.prepare("INSERT INTO edit_sequence_history(data_json) VALUES(?)");
                insert.addBindValue(QString::fromUtf8(QJsonDocument(QJsonObject{{"entries", QJsonArray{QJsonObject{{"sequence", QJsonDocument::fromJson(bytes).object()}}}}}).toJson()));
                require(insert.exec(), insert.lastError().text());
            } else if (location == 2) {
                insert.prepare("INSERT INTO content_history(scope_type,snapshot_json) VALUES('project',?)");
                insert.addBindValue(QString::fromUtf8(QJsonDocument(QJsonObject{{"editSequences", QJsonArray{QJsonDocument::fromJson(bytes).object()}}}).toJson()));
                require(insert.exec(), insert.lastError().text());
            }
            require(sanitizeEditSequencesForPackage(db, true, true, true, &error, false), error);
            require(scalar(db, "SELECT count(*) FROM edit_sequence_versions") == "0" && scalar(db, "SELECT count(*) FROM edit_sequence_history") == "0", "visual replacement leaked into excluded package");
        }
    });
    std::cout << "PASS excluded visual replacement records removed from current sequence, undo history and project snapshots\n";
}
}
int main(int argc, char** argv) {
    QCoreApplication app(argc, argv); QTemporaryDir settings;
    QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    try { recordsAndValidation(); changesMissingAndCopies(); transactionsMigrationAndPackages(); packageHistoryExclusion(); return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
