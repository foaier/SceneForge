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
void sql(QSqlDatabase& db, const QString& statement) { QSqlQuery q(db); require(q.exec(statement), q.lastError().text()); }
QString scalar(QSqlDatabase& db, const QString& statement) { QSqlQuery q(db); require(q.exec(statement) && q.next(), q.lastError().text()); return q.value(0).toString(); }
void write(QSqlDatabase& db, const QString& statement, const QString& text)
{ QSqlQuery q(db); q.prepare(statement); q.addBindValue(text); require(q.exec(), q.lastError().text()); }
struct Fixture {
    QTemporaryDir root; ProjectController c; QString version, path, dbPath, clipId;
    Fixture() {
        require(c.setLibraryRoot(root.path()) && c.createProject("遮罩存储", {}, "series"), c.errorMessage());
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
        auto effect = defaultSequenceVideoEffect("mask", 100, id()); effect.parameters["strength"].keys = {{10, 0, "linear"}, {80, .5, "smooth"}};
        auto& mask = *effect.mask; mask.inverted = true;
        mask.contours.append({id(), {{.2, .2}, {.4, .2}, {.4, .4}, {.2, .4}}});
        mask.keys = {{10, "linear", mask.contours}, {80, "hold", mask.contours}};
        for (auto& point : mask.keys[1].contours[1].points) point += QPointF(.2, .1);
        return {{"clipId", clipId}, {"effects", sequenceVideoEffectsJson({effect}).toVariantList()}};
    }
    void apply(const QVariantMap& values) { const auto base = snapshot(), preview = c.previewEditSequenceVideoEffects(base, values);
        require(preview["ready"].toBool() && c.applyEditSequenceVideoEffects(base, values, preview["confirmation"].toString()), c.errorMessage() + preview["error"].toString()); }
};
void transactions()
{
    Fixture f; const auto original = f.sequence(); const auto baseline = f.snapshot(), history = f.c.editSequenceHistory(baseline), values = f.request();
    const auto preview = f.c.previewEditSequenceVideoEffects(baseline, values);
    const auto key = preview["confirmation"].toString();
    require(preview["ready"].toBool() && preview["canApply"].toBool() && f.sequence() == original, "preview changed saved sequence");
    auto changed = values; changed["effects"] = QVariantList{};
    require(!f.c.applyEditSequenceVideoEffects(baseline, changed, key) && !f.c.applyEditSequenceVideoEffects(baseline, values, ""), "unconfirmed effects applied");
    auto geometry = values; auto items = geometry["effects"].toList(); auto item = items[0].toMap(); auto mask = item["mask"].toMap();
    mask["inverted"] = false; item["mask"] = mask; items[0] = item; geometry["effects"] = items;
    require(!f.c.applyEditSequenceVideoEffects(baseline, geometry, key) && f.sequence() == original, "geometry change reused old confirmation");
    mask["contours"] = QVariantList{}; item["mask"] = mask; items[0] = item; geometry["effects"] = items;
    require(!f.c.previewEditSequenceVideoEffects(baseline, geometry)["ready"].toBool() && f.sequence() == original, "invalid mask changed project");
    for (const auto* table : {"edit_sequence_versions", "edit_sequence_history"}) {
        database(f.dbPath, [&](auto& db) { sql(db, QString("CREATE TRIGGER effect_failure BEFORE INSERT ON %1 BEGIN SELECT RAISE(ABORT,'test'); END").arg(table)); });
        require(!f.c.applyEditSequenceVideoEffects(baseline, values, key) && f.sequence() == original && f.c.editSequenceHistory(baseline) == history, "save failure changed content or history");
        database(f.dbPath, [](auto& db) { sql(db, "DROP TRIGGER effect_failure"); });
    }
    require(f.c.applyEditSequenceVideoEffects(baseline, values, key), f.c.errorMessage()); const auto saved = f.sequence();
    const auto& savedMask = *saved.videoTracks[0].clips[0].effects[0].mask;
    require(savedMask.inverted && savedMask.contours.size() == 2 && savedMask.keys.size() == 2
        && savedMask.keys[1].contours[1].points[0] == QPointF(.4, .3), "mask geometry did not survive confirmation");
    require(f.c.undoEditSequence(f.snapshot()) && f.sequence().videoTracks[0].clips[0].effects.isEmpty() && f.c.redoEditSequence(f.snapshot()), f.c.errorMessage());
    const auto stale = f.snapshot(); ProjectInfo info; ProjectDraft draft; QString error;
    require(f.c.captureEditSequence(stale, &info, &draft, &error) && f.c.closeProject() && f.c.openProject(f.path), error + f.c.errorMessage());
    require(f.sequence().videoTracks == saved.videoTracks && !f.c.applyEditSequenceVideoEffects(stale, changed, key), "reopen lost effects or accepted stale window");
    require(f.c.closeProject(), f.c.errorMessage()); ProjectInfo restored;
    require(ProjectPackageService::createPackage(info, f.root.filePath("effects.sfpackage"), ProjectPackageContents{}, &error)
        && ProjectPackageService::restorePackage(f.root.filePath("effects.sfpackage"), f.root.path(), &restored, &error), error);
    require(f.c.openProject(restored.path) && f.c.selectEpisode(saved.episodeId) && f.sequence().videoTracks == saved.videoTracks, f.c.errorMessage());
    std::cout << "PASS effects preview, bound confirmation, two save rollback points, history/reopen/stale and package restore\n";
}
void migration()
{
    Fixture f; auto grade = defaultSequenceVideoEffect("colorGrade", 100, id()); grade.parameters["exposure"].value = .5;
    f.apply({{"clipId", f.clipId}, {"effects", sequenceVideoEffectsJson({grade}).toVariantList()}});
    require(f.snapshot()["sequence"].toMap()["formatVersion"].toInt() == 20, "legacy grade fixture must be format20");
    require(f.c.closeProject(), f.c.errorMessage()); QString current, history;
    database(f.dbPath, [&](auto& db) { current = scalar(db, "SELECT data_json FROM edit_sequence_versions"); history = scalar(db, "SELECT data_json FROM edit_sequence_history"); sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=56"); });
    require(f.c.openProject(f.path), f.c.errorMessage());
    database(f.dbPath, [&](auto& db) { require(scalar(db, "PRAGMA user_version") == "64" && scalar(db, "SELECT data_json FROM edit_sequence_versions") == current
        && scalar(db, "SELECT data_json FROM edit_sequence_history") == history, "migration rewrote legacy bytes"); });
    const auto backups = QDir(f.path + "/backups/migrations").entryList({"before-schema-57-*.sqlite"}, QDir::Files);
    require(backups.size() == 1, "missing pre-migration backup");
    database(f.path + "/backups/migrations/" + backups[0], [&](auto& db) { require(scalar(db, "PRAGMA user_version") == "56"
        && scalar(db, "SELECT data_json FROM edit_sequence_versions") == current, "backup content changed"); });
    std::cout << "PASS schema56 backup, schema57 migration, unchanged legacy sequence and history bytes\n";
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
                QJsonArray old; for (const auto& item : history["entries"].toArray()) if (item.toObject()["sequence"].toObject()["formatVersion"].toInt() < 21) old.append(item);
                history["entries"] = old; history["redoIds"] = QJsonArray{};
                write(db, "UPDATE edit_sequence_history SET data_json=?", QString::fromUtf8(QJsonDocument(history).toJson(QJsonDocument::Compact)));
                auto snapshot = QJsonDocument::fromJson(scalar(db, "SELECT snapshot_json FROM content_history WHERE scope_type='project' LIMIT 1").toUtf8()).object();
                snapshot["editSequences"] = QJsonArray{QJsonObject::fromVariantMap(future)};
                write(db, "UPDATE content_history SET snapshot_json=? WHERE scope_type='project'", QString::fromUtf8(QJsonDocument(snapshot).toJson(QJsonDocument::Compact)));
            } else sql(db, "DELETE FROM content_history WHERE scope_type='project'");
            sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=56");
        });
        const auto before = QDir(f.path + "/backups/migrations").entryList(QDir::Files);
        require(!f.c.openProject(f.path), "old schema accepted future effect fields");
        database(f.dbPath, [&](auto& db) { require(scalar(db, "PRAGMA user_version") == "56", "rejected migration modified schema"); });
        require(QDir(f.path + "/backups/migrations").entryList(QDir::Files) == before, "rejection wrote a migration backup");
    }
    std::cout << "PASS future effects rejected in current/undo/project history before migration writes\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir settings; QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    try { transactions(); migration(); futureFields(); return 0; }
    catch (const std::exception& failure) { std::cerr << failure.what() << '\n'; return 1; }
}
