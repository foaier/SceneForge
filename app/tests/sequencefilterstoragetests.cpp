#include "../src/project/projectcontroller.h"
#include "../src/project/projectpackageservice.h"
#include "../src/project/editsequencecodec.h"
#include "../src/project/sequencevideoeffectcodec.h"
#include <QCoreApplication>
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
void require(bool ok, const QString& text, std::source_location at = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(at.line()) + ": " + text).toStdString()); }
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
void database(const QString& path, const std::function<void(QSqlDatabase&)>& action)
{
    const auto name = id();
    { auto db = QSqlDatabase::addDatabase("QSQLITE", name); db.setDatabaseName(path); require(db.open(), db.lastError().text()); action(db); db.close(); }
    QSqlDatabase::removeDatabase(name);
}
void sql(QSqlDatabase& db, const QString& statement) { QSqlQuery query(db); require(query.exec(statement), query.lastError().text()); }
QString scalar(QSqlDatabase& db, const QString& statement) { QSqlQuery query(db); require(query.exec(statement) && query.next(), query.lastError().text()); return query.value(0).toString(); }
void write(QSqlDatabase& db, const QString& statement, const QString& value)
{ QSqlQuery query(db); query.prepare(statement); query.addBindValue(value); require(query.exec(), query.lastError().text()); }
struct Fixture {
    QTemporaryDir root; ProjectController projects; QString version, path, dbPath, clipId;
    Fixture() {
        require(projects.setLibraryRoot(root.path()) && projects.createProject("滤镜存储", {}, "series"), projects.errorMessage());
        version = projects.createEditSequence(projects.editSequenceSnapshot(), "剪辑", "中文", 25, 1, 320, 180);
        require(!version.isEmpty(), projects.errorMessage()); auto candidate = sequence();
        SequenceVideoClip clip; clipId = clip.id = id(); clip.source = {id(), QString(64, 'a'), id(), 0};
        clip.sourceFrameCount = 100; clip.sourceIn = 10; clip.sourceOut = 90; candidate.videoTracks[0].clips = {clip}; candidate.revisionId = id();
        path = projects.currentProjectPath(); dbPath = path + "/project.sqlite"; require(projects.closeProject(), projects.errorMessage());
        ProjectRepository repository; ProjectInfo info; ProjectDraft draft; QString error;
        require(repository.setLibraryRoot(root.path(), &error) && repository.openProject(path, &info, &error) && repository.loadDraft(&draft, &error), error);
        // 这里只验证持久化和迁移；虚构来源身份不作为实际媒体处理证据。
        draft.editSequences = {candidate}; require(repository.saveDraft(draft, &error), error); repository.closeProject(); require(projects.openProject(path), projects.errorMessage());
    }
    QVariantMap baseline() const { return projects.editSequenceSnapshot(version); }
    EditSequenceDraft sequence() const {
        EditSequenceDraft result; QString error; require(decodeEditSequence(QJsonDocument(QJsonObject::fromVariantMap(baseline()["sequence"].toMap())).toJson(), &result, &error), error); return result;
    }
    QVariantMap request(const QString& kind = "blur") const {
        auto effect = defaultSequenceVideoEffect(kind, 100, id());
        effect.parameters["strength"].keys = {{10, 0, "linear"}, {80, .75, "smooth"}};
        QList<SequenceVideoEffect> effects{effect};
        if (kind == "blur") {
            auto sharpen = defaultSequenceVideoEffect("sharpen", 100, id()); sharpen.parameters["amount"].value = 2;
            auto grain = defaultSequenceVideoEffect("grain", 100, id()); grain.mode = "color";
            auto style = defaultSequenceVideoEffect("style", 100, id()); style.mode = "sepia";
            effects.append(sharpen); effects.append(grain); effects.append(style);
        }
        return {{"clipId", clipId}, {"effects", sequenceVideoEffectsJson(effects).toVariantList()}};
    }
    void apply(const QVariantMap& values) {
        const auto before = baseline(), review = projects.previewEditSequenceVideoEffects(before, values);
        require(review["ready"].toBool(), review["error"].toString());
        const bool saved = projects.applyEditSequenceVideoEffects(before, values, review["confirmation"].toString()); require(saved, projects.errorMessage());
    }
};
void transactions()
{
    Fixture f; const auto values = f.request(), baseline = f.baseline(), history = f.projects.editSequenceHistory(baseline); const auto original = f.sequence();
    const auto review = f.projects.previewEditSequenceVideoEffects(baseline, values); const auto token = review["confirmation"].toString();
    require(review["ready"].toBool() && f.sequence() == original, "preview changed sequence");
    require(review["notices"].toStringList().join(';').contains("创作圣经"), "appearance/style review notice missing");
    auto modified = values; auto effects = modified["effects"].toList(); auto effect = effects[0].toMap(); auto parameters = effect["parameters"].toMap();
    parameters["radius"] = QVariantMap{{"value", .02}, {"keys", QVariantList{}}}; effect["parameters"] = parameters; effects[0] = effect; modified["effects"] = effects;
    require(!f.projects.applyEditSequenceVideoEffects(baseline, modified, token) && f.sequence() == original, "changed sampled color reused confirmation");
    for (const auto* table : {"edit_sequence_versions", "edit_sequence_history"}) {
        database(f.dbPath, [&](auto& db) { sql(db, QString("CREATE TRIGGER key_failure BEFORE INSERT ON %1 BEGIN SELECT RAISE(ABORT,'test'); END").arg(table)); });
        require(!f.projects.applyEditSequenceVideoEffects(baseline, values, token) && f.sequence() == original && f.projects.editSequenceHistory(baseline) == history,
            "save failure changed effects/history");
        database(f.dbPath, [](auto& db) { sql(db, "DROP TRIGGER key_failure"); });
    }
    f.apply(values); const auto saved = f.sequence(); const auto& key = saved.videoTracks[0].clips[0].effects[0];
    require(f.baseline()["sequence"].toMap()["formatVersion"] == 23 && key.kind == "blur" && key.parameters["radius"].value == .01
        && key.parameters["strength"].keys.size() == 2, "filter state not persisted");
    require(saved.videoTracks[0].clips[0].effects.size() == 4 && saved.videoTracks[0].clips[0].effects[2].mode == "color"
        && saved.videoTracks[0].clips[0].effects[3].mode == "sepia", "filter order or modes lost");
    require(f.projects.undoEditSequence(f.baseline()) && f.sequence().videoTracks[0].clips[0].effects.isEmpty() && f.projects.redoEditSequence(f.baseline()), f.projects.errorMessage());
    ProjectInfo info; ProjectDraft draft; QString error; const auto old = f.baseline();
    require(f.projects.captureEditSequence(old, &info, &draft, &error) && f.projects.closeProject() && f.projects.openProject(f.path), error + f.projects.errorMessage());
    require(f.sequence().videoTracks == saved.videoTracks && !f.projects.applyEditSequenceVideoEffects(old, modified, token), "reopen lost key or old window wrote changes");
    const auto copied = f.projects.copyEditSequence(f.baseline(), "独立滤镜副本"); require(!copied.isEmpty(), f.projects.errorMessage());
    const auto copiedBaseline = f.projects.editSequenceSnapshot(copied), copiedSequence = copiedBaseline["sequence"].toMap();
    const auto copiedClip = copiedSequence["videoTracks"].toList()[0].toMap()["clips"].toList()[0].toMap();
    // 独立版本保留片段身份以支持版本比较；独立性由版本身份及编辑互不影响验证。
    require(copied != f.version && copiedSequence["parentVersionId"] == f.version && copiedClip["id"] == f.clipId
        && copiedClip["effects"].toList()[0].toMap()["parameters"] == values["effects"].toList()[0].toMap()["parameters"], "copy lost version relationship or filter settings");
    auto copiedEffects = copiedClip["effects"].toList(); auto copiedEffect = copiedEffects[0].toMap();
    copiedEffect["enabled"] = false; copiedEffects[0] = copiedEffect;
    const QVariantMap copiedRequest{{"clipId", f.clipId}, {"effects", copiedEffects}};
    const auto copiedReview = f.projects.previewEditSequenceVideoEffects(copiedBaseline, copiedRequest);
    require(copiedReview["ready"].toBool() && f.projects.applyEditSequenceVideoEffects(copiedBaseline, copiedRequest, copiedReview["confirmation"].toString())
        && f.sequence().videoTracks == saved.videoTracks, "editing independent copy changed original key");
    require(f.projects.undoEditSequence(f.projects.editSequenceSnapshot(copied)) && f.sequence().videoTracks == saved.videoTracks,
        "copy undo changed original version");
    require(f.projects.closeProject(), f.projects.errorMessage()); ProjectInfo restored;
    require(ProjectPackageService::createPackage(info, f.root.filePath("key.sfpackage"), ProjectPackageContents{}, &error)
        && ProjectPackageService::restorePackage(f.root.filePath("key.sfpackage"), f.root.path(), &restored, &error), error);
    require(f.projects.openProject(restored.path) && f.projects.selectEpisode(saved.episodeId) && f.sequence().videoTracks == saved.videoTracks, f.projects.errorMessage());
    std::cout << "PASS bound key confirmation, rollback, undo/redo, reopen, stale guards, independent copy and package restore\n";
}
void migration()
{
    Fixture f; f.apply(f.request("chromaKey")); require(f.baseline()["sequence"].toMap()["formatVersion"] == 22, "legacy key fixture");
    require(f.projects.closeProject(), f.projects.errorMessage()); QString current, history;
    database(f.dbPath, [&](auto& db) { current = scalar(db, "SELECT data_json FROM edit_sequence_versions"); history = scalar(db, "SELECT data_json FROM edit_sequence_history"); sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=58"); });
    require(f.projects.openProject(f.path), f.projects.errorMessage());
    database(f.dbPath, [&](auto& db) { require(scalar(db, "PRAGMA user_version") == "64" && scalar(db, "SELECT data_json FROM edit_sequence_versions") == current
        && scalar(db, "SELECT data_json FROM edit_sequence_history") == history, "schema59 rewrote legacy bytes"); });
    const auto backups = QDir(f.path + "/backups/migrations").entryList({"before-schema-59-*.sqlite"}, QDir::Files);
    require(backups.size() == 1, "missing schema58 backup");
    database(f.path + "/backups/migrations/" + backups[0], [&](auto& db) { require(scalar(db, "PRAGMA user_version") == "58"
        && scalar(db, "SELECT data_json FROM edit_sequence_versions") == current, "pre-upgrade backup changed"); });
    std::cout << "PASS schema58 backup, schema59 migration and exact old JSON preservation\n";
}
void premature()
{
    for (int location = 0; location < 3; ++location) {
        Fixture f; f.apply(f.request()); const auto future = f.baseline()["sequence"].toMap();
        if (location > 0) require(f.projects.undoEditSequence(f.baseline()), f.projects.errorMessage());
        require(f.projects.closeProject(), f.projects.errorMessage());
        database(f.dbPath, [&](auto& db) {
            if (location == 2) {
                auto history = QJsonDocument::fromJson(scalar(db, "SELECT data_json FROM edit_sequence_history").toUtf8()).object();
                QJsonArray old; for (const auto& entry : history["entries"].toArray()) if (entry.toObject()["sequence"].toObject()["formatVersion"].toInt() < 23) old.append(entry);
                history["entries"] = old; history["redoIds"] = QJsonArray{};
                write(db, "UPDATE edit_sequence_history SET data_json=?", QString::fromUtf8(QJsonDocument(history).toJson(QJsonDocument::Compact)));
                auto snapshot = QJsonDocument::fromJson(scalar(db, "SELECT snapshot_json FROM content_history WHERE scope_type='project' LIMIT 1").toUtf8()).object();
                snapshot["editSequences"] = QJsonArray{QJsonObject::fromVariantMap(future)};
                write(db, "UPDATE content_history SET snapshot_json=? WHERE scope_type='project'", QString::fromUtf8(QJsonDocument(snapshot).toJson(QJsonDocument::Compact)));
            } else sql(db, "DELETE FROM content_history WHERE scope_type='project'");
            sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=58");
        });
        const auto backups = QDir(f.path + "/backups/migrations").entryList(QDir::Files);
        require(!f.projects.openProject(f.path), "schema58 accepted future filter fields");
        database(f.dbPath, [&](auto& db) { require(scalar(db, "PRAGMA user_version") == "58", "rejected upgrade changed schema"); });
        require(QDir(f.path + "/backups/migrations").entryList(QDir::Files) == backups, "rejected upgrade wrote backup");
    }
    std::cout << "PASS premature key fields rejected in current/undo/project history before migration writes\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir settings; QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    try { transactions(); migration(); premature(); return 0; }
    catch (const std::exception& failure) { std::cerr << failure.what() << '\n'; return 1; }
}
