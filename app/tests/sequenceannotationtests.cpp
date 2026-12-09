#include "../src/project/editsequencecodec.h"
#include "../src/project/editsequencediff.h"
#include "../src/project/editsequenceformat.h"
#include "../src/project/projectcontroller.h"
#include "../src/project/projectpackageservice.h"
#include "../src/project/sequencesubtitles.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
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
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
void database(const QString& path, const std::function<void(QSqlDatabase&)>& action)
{
    const auto name = id();
    { auto db = QSqlDatabase::addDatabase("QSQLITE", name); db.setDatabaseName(path);
      require(db.open(), db.lastError().text()); action(db); db.close(); }
    QSqlDatabase::removeDatabase(name);
}
void sql(QSqlDatabase& db, const QString& query)
{ QSqlQuery q(db); require(q.exec(query), q.lastError().text()); }
QString scalar(QSqlDatabase& db, const QString& query)
{ QSqlQuery q(db); require(q.exec(query) && q.next(), q.lastError().text()); return q.value(0).toString(); }
QByteArray bytes(const QString& path)
{ QFile file(path); require(file.open(QIODevice::ReadOnly), file.errorString()); return file.readAll(); }
QVariantMap values(const QString& kind = "todo", const QString& position = "17", bool done = false)
{ return {{"kind", kind}, {"title", "核对镜头衔接"}, {"body", "对白结束后留出停顿。"}, {"position", position}, {"mode", "frames"}, {"completed", done}}; }
EditSequenceDraft read(const QVariantMap& snapshot)
{
    EditSequenceDraft sequence; QString error;
    require(decodeEditSequence(QJsonDocument(QJsonObject::fromVariantMap(snapshot["sequence"].toMap())).toJson(), &sequence, &error), error);
    return sequence;
}
struct Fixture {
    QTemporaryDir root; ProjectController controller; QString path, version, dbPath;
    Fixture() {
        ProjectRepository repository; ProjectInfo info; ProjectDraft draft; QString error;
        require(repository.setLibraryRoot(root.path(), &error) && repository.createProject("Annotations", {}, "series", &info, &error)
            && repository.loadDraft(&draft, &error), error);
        EditSequenceDraft sequence; sequence.sequenceId = id(); sequence.versionId = id(); sequence.revisionId = id();
        sequence.episodeId = draft.episodes[0].id; sequence.name = "原版"; sequence.language = "中文";
        SequenceVideoClip clip; clip.id = id(); clip.source = {id(), QString(64, 'a'), id(), 0};
        clip.sourceFrameCount = 500; clip.sourceOut = 250;
        sequence.videoTracks = {{id(), "画面", true, {clip}}};
        sequence.subtitleBindings = {{id(), id(), id(), sequenceTimelineDigest(sequence), 0, 1000, 0}};
        draft.editSequences = {sequence};
        // 只验证内容及持久化，不把虚构素材和字幕来源声明为可播放。
        require(repository.saveDraft(draft, &error), error); repository.closeProject();
        path = info.path; version = sequence.versionId; dbPath = QDir(path).filePath("project.sqlite");
        require(controller.setLibraryRoot(root.path()) && controller.openProject(path), controller.errorMessage());
    }
    QVariantMap snapshot() { return controller.editSequenceSnapshot(version); }
    EditSequenceDraft sequence() { return read(snapshot()); }
};
void structureAndExactPosition()
{
    Fixture f; const auto original = f.sequence(); auto sequence = original; QString error; QByteArray encoded;
    sequence.annotations = {{id(), "todo", "审查", "", {17, 25}, false}};
    const auto annotation = sequence.annotations[0];
    require(encodeEditSequence(sequence, &encoded, &error), error);
    const auto json = QJsonDocument::fromJson(encoded).object();
    require(json["formatVersion"].toInt() == 5 && read({{"sequence", json.toVariantMap()}}) == sequence, "annotation roundtrip");
    require(sequenceTimelineDigest(sequence) == sequenceTimelineDigest(original), "annotations invalidated subtitle digest");
    const auto diff = compareSequenceContents(original, sequence);
    require(!diff.empty(), "annotation difference missing");
    for (const auto& change : diff) require(change.toMap()["objectPath"].toString().startsWith("/annotations"), "annotation generated unrelated clip differences");
    for (int pass = 0; pass < 9; ++pass) for (const auto rate : {sceneforge::media::FrameRate{12, 1}, {30000, 1001}, {25, 1}}) {
        EditSequenceDraft next; QStringList notices;
        require(planSequenceFormat(sequence, {1920, 1080, 2, rate}, &next, &notices, &error), error);
        require(next.annotations[0] == annotation, "frame-rate change quantized stored annotation");
        sequence = next;
    }
    require(sceneforge::media::frameAtBoundary(sequence.annotations[0].position, sequence.frameRate) == 17, "annotation drift");
    const auto reject = [&](const QJsonObject& malformed) {
        auto output = original;
        require(!decodeEditSequence(QJsonDocument(malformed).toJson(), &output, &error) && output == original, "malformed annotation accepted or replaced output");
    };
    for (const auto field : {"id", "kind", "title", "body", "completed", "positionNumerator", "positionDenominator"}) {
        auto broken = json; auto list = broken["annotations"].toArray(); auto item = list[0].toObject();
        item.remove(field); list[0] = item; broken["annotations"] = list; reject(broken);
    }
    for (const auto pair : QList<QPair<QString, QJsonValue>>{{"kind", "other"}, {"completed", "yes"}, {"title", " "},
            {"positionNumerator", "-1"}, {"positionNumerator", "+17"}, {"positionNumerator", 17},
            {"positionDenominator", "0"}, {"positionDenominator", "50"}, {"unknown", true}, {"id", original.videoTracks[0].id}}) {
        auto broken = json; auto list = broken["annotations"].toArray(); auto item = list[0].toObject();
        item[pair.first] = pair.second; list[0] = item; broken["annotations"] = list;
        // 17/50 是合法有理数，单独以未约分的 34/50 检查严格规范化。
        if (pair.first == "positionDenominator" && pair.second == QJsonValue("50")) { item["positionNumerator"] = "34"; list[0] = item; broken["annotations"] = list; }
        reject(broken);
    }
    auto legacy = json; legacy["formatVersion"] = 4; reject(legacy);
    auto wrongState = original; wrongState.annotations = {annotation}; wrongState.annotations[0].kind = "note"; wrongState.annotations[0].completed = true;
    require(!validateEditSequence(wrongState, &error), "completed non-todo accepted");
    wrongState.annotations = {annotation, annotation}; require(!validateEditSequence(wrongState, &error), "duplicate annotation identity accepted");
    std::cout << "PASS strict codec, metadata-only differences, unchanged subtitle digest and repeated exact rate mapping\n";
}
void editsAndPersistence()
{
    Fixture f; auto& c = f.controller; const auto original = f.sequence(); const auto stale = f.snapshot();
    require(c.saveEditSequenceAnnotation(f.snapshot(), {}, values()), c.errorMessage());
    auto sequence = f.sequence(); const auto annotationId = sequence.annotations[0].id;
    require(sequence.videoTracks == original.videoTracks && sequence.subtitleBindings == original.subtitleBindings
        && sequenceTimelineDigest(sequence) == sequenceTimelineDigest(original), "annotation modified media or subtitle mapping");
    require(!c.saveEditSequenceAnnotation(stale, {}, values()) && !c.editSequenceAnnotations(stale)["ready"].toBool(), "stale annotation snapshot accepted");
    require(c.saveEditSequenceAnnotation(f.snapshot(), {}, values("note", "0")), c.errorMessage());
    const auto view = c.editSequenceAnnotations(f.snapshot());
    require(view["ready"].toBool() && view["items"].toList()[0].toMap()["frame"].toLongLong() == 0, "annotation sorting");
    require(c.changeEditSequenceFormat(f.snapshot(), {{"width", 1920}, {"height", 1080}, {"channels", 2},
        {"rateNumerator", 12}, {"rateDenominator", 1}}, true), c.errorMessage());
    require(c.saveEditSequenceAnnotation(f.snapshot(), annotationId, values("todo", "8", true)), c.errorMessage());
    require(f.sequence().annotations[0].position == sceneforge::media::FrameBoundary{17, 25}, "completion quantized exact position");
    require(c.changeEditSequenceFormat(f.snapshot(), {{"width", 1920}, {"height", 1080}, {"channels", 2},
        {"rateNumerator", 25}, {"rateDenominator", 1}}, true), c.errorMessage());
    require(c.editSequenceAnnotations(f.snapshot())["items"].toList()[1].toMap()["frame"].toLongLong() == 17, "round trip position");
    const auto copy = c.copyEditSequence(f.snapshot(), "独立副本"); require(!copy.isEmpty(), c.errorMessage());
    const auto copied = c.editSequenceSnapshot(copy)["sequence"];
    require(!c.removeEditSequenceAnnotation(f.snapshot(), annotationId, false), "deletion without confirmation");
    require(c.removeEditSequenceAnnotation(f.snapshot(), annotationId, true) && f.sequence().annotations.size() == 1, c.errorMessage());
    require(c.undoEditSequence(f.snapshot()) && f.sequence().annotations[0].completed && c.redoEditSequence(f.snapshot())
        && c.editSequenceSnapshot(copy)["sequence"] == copied, "undo or delete affected independent version");
    const auto before = f.sequence(); const auto history = c.editSequenceHistory(f.snapshot());
    for (const auto table : {"edit_sequence_versions", "edit_sequence_history"}) {
        database(f.dbPath, [&](auto& db) { sql(db, QString("CREATE TRIGGER annotation_failure BEFORE INSERT ON %1 BEGIN SELECT RAISE(ABORT,'controlled failure'); END").arg(table)); });
        require(!c.saveEditSequenceAnnotation(f.snapshot(), {}, values()) && f.sequence() == before
            && c.editSequenceHistory(f.snapshot()) == history, "failed save modified content/history");
        database(f.dbPath, [](auto& db) { sql(db, "DROP TRIGGER annotation_failure"); });
    }
    auto bad = values(); bad["completed"] = "true"; require(!c.saveEditSequenceAnnotation(f.snapshot(), {}, bad), "non-bool completion accepted");
    bad = values(); bad["position"] = "2e4"; require(!c.saveEditSequenceAnnotation(f.snapshot(), {}, bad), "exponential frame accepted");
    bad = values(); bad["extra"] = true; require(!c.saveEditSequenceAnnotation(f.snapshot(), {}, bad), "unknown field accepted");
    bad = values(); bad["title"] = " "; require(!c.saveEditSequenceAnnotation(f.snapshot(), {}, bad), "empty title accepted");
    require(f.sequence() == before, "failed validation changed sequence");
    require(c.closeProject() && c.openProject(f.path) && f.sequence() == before, "reopen lost annotations");
    const auto episode = c.currentEpisodeId(); require(c.duplicateEpisode(episode), c.errorMessage()); c.retrySave();
    QElapsedTimer timer; timer.start();
    while (c.saveStatus() != "saved" && c.saveStatus() != "failed" && timer.elapsed() < 10000) { QCoreApplication::processEvents(); QThread::msleep(2); }
    require(c.saveStatus() == "saved", c.errorMessage());
    const auto duplicate = read(c.editSequenceSnapshot(c.editSequences()[0].toMap()["versionId"].toString()));
    require(duplicate.annotations.size() == before.annotations.size() && duplicate.annotations[0].id != before.annotations[0].id
        && duplicate.annotations[0].position == before.annotations[0].position, "episode duplication identity or time lost");
    require(c.selectEpisode(episode), c.errorMessage());
    ProjectInfo info; ProjectDraft draft; QString error;
    require(c.captureEditSequence(f.snapshot(), &info, &draft, &error) && c.closeProject(), error);
    const auto package = f.root.filePath("annotations.sfpackage"); ProjectInfo restored;
    require(ProjectPackageService::createPackage(info, package, {}, &error)
        && ProjectPackageService::restorePackage(package, f.root.path(), &restored, &error)
        && c.openProject(restored.path) && c.selectEpisode(episode) && f.sequence() == before, error + c.errorMessage());
    require(c.undoEditSequence(f.snapshot()) && f.sequence().annotations.size() == 2, "package lost annotation history");
    require(c.closeProject() && c.openProject(f.path) && c.selectEpisode(episode) && f.sequence() == before, "package restoration changed original");
    std::cout << "PASS atomic edits, exact completion, stale inputs, independent versions, undo/redo, episode copy, reopen and package\n";
}
void migration()
{
    Fixture f; auto& c = f.controller; require(c.closeProject(), c.errorMessage()); QString content, history;
    database(f.dbPath, [&](auto& db) {
        sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=40"); content = scalar(db, "SELECT data_json FROM edit_sequence_versions");
        history = scalar(db, "SELECT data_json FROM edit_sequence_history");
    });
    require(c.openProject(f.path) && c.closeProject(), c.errorMessage());
    database(f.dbPath, [&](auto& db) {
        require(scalar(db, "PRAGMA user_version") == "64" && scalar(db, "SELECT data_json FROM edit_sequence_versions") == content
            && scalar(db, "SELECT data_json FROM edit_sequence_history") == history, "migration rewrote old bytes");
    });
    const auto backups = QDir(QDir(f.path).filePath("backups/migrations")).entryInfoList({"before-schema-41-*.sqlite"}, QDir::Files);
    require(backups.size() == 1, "annotation migration backup missing");
    database(backups[0].absoluteFilePath(), [&](auto& db) {
        require(scalar(db, "PRAGMA user_version") == "40" && scalar(db, "SELECT data_json FROM edit_sequence_versions") == content
            && scalar(db, "SELECT data_json FROM edit_sequence_history") == history, "backup mismatched");
    });
    require(c.openProject(f.path) && c.saveEditSequenceAnnotation(f.snapshot(), {}, values()) && c.closeProject(), c.errorMessage());
    database(f.dbPath, [](auto& db) { sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=40"); });
    auto originalBytes = bytes(f.dbPath);
    require(!c.openProject(f.path) && bytes(f.dbPath) == originalBytes, "premature annotation upgraded or damaged old DB");
    database(f.dbPath, [](auto& db) { sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=41"); });
    require(c.openProject(f.path) && c.undoEditSequence(f.snapshot()) && c.closeProject(), c.errorMessage());
    database(f.dbPath, [](auto& db) { sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=40"); }); originalBytes = bytes(f.dbPath);
    require(!c.openProject(f.path) && bytes(f.dbPath) == originalBytes, "future annotation hidden in history accepted");
    std::cout << "PASS v40 backup, untouched old JSON and refusal of future annotation in current/history\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir config;
    QCoreApplication::setOrganizationName("SceneForgeAnnotationTests"); QCoreApplication::setApplicationName("Annotations");
    QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, config.path());
    try { structureAndExactPosition(); editsAndPersistence(); migration(); }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
    return 0;
}
