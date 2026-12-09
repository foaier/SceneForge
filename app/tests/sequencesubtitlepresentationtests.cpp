#include "../src/project/sequencesubtitles.h"
#include "../src/project/editsequencecodec.h"
#include "../src/project/editsequencediff.h"
#include "../src/project/projectcontroller.h"
#include "../src/project/projectpackageservice.h"
#include "../src/project/sequencegroups.h"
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
void require(bool value, const QString& message, std::source_location at = std::source_location::current())
{ if (!value) throw std::runtime_error((QString::number(at.line()) + ": " + message).toStdString()); }
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
void database(const QString& path, const std::function<void(QSqlDatabase&)>& action)
{
    const auto name = id();
    { auto db = QSqlDatabase::addDatabase("QSQLITE", name); db.setDatabaseName(path); require(db.open(), db.lastError().text()); action(db); db.close(); }
    QSqlDatabase::removeDatabase(name);
}
void sql(QSqlDatabase& db, const QString& statement)
{ QSqlQuery query(db); require(query.exec(statement), query.lastError().text()); }
QString scalar(QSqlDatabase& db, const QString& statement)
{ QSqlQuery query(db); require(query.exec(statement) && query.next(), query.lastError().text()); return query.value(0).toString(); }
QByteArray bytes(const QString& path)
{ QFile file(path); require(file.open(QIODevice::ReadOnly), file.errorString()); return file.readAll(); }
SubtitleTrackDraft subtitle(const QString& episode, const QString& text)
{
    SubtitleTrackDraft result; result.id = id(); result.revisionId = id(); result.episodeId = episode; result.language = "中文";
    SubtitleSegmentDraft segment; segment.id = id(); segment.revisionId = id(); segment.dialogueId = id(); segment.candidateId = id();
    segment.text = text; segment.endMilliseconds = 1000; result.segments = {segment}; return result;
}
struct Fixture {
    QTemporaryDir root; ProjectController c; ProjectInfo info; QString version, path, dbPath;
    Fixture()
    {
        ProjectRepository repository; ProjectDraft draft; QString error;
        require(repository.setLibraryRoot(root.path(), &error) && repository.createProject("字幕显示组织", {}, "series", &info, &error)
            && repository.loadDraft(&draft, &error), error);
        draft.subtitleTracks = {subtitle(draft.episodes[0].id, "上方字幕"), subtitle(draft.episodes[0].id, "下方字幕")};
        require(repository.saveDraft(draft, &error), error); repository.closeProject();
        path = info.path; dbPath = QDir(path).filePath("project.sqlite");
        require(c.setLibraryRoot(root.path()) && c.openProject(path), c.errorMessage());
        version = c.createEditSequence(c.editSequenceSnapshot(), "主版本", "中文", 25, 1, 1920, 1080);
        require(!version.isEmpty(), c.errorMessage());
        for (const auto& track : c.subtitleTracks()) require(c.bindEditSequenceSubtitles(snapshot(), {}, track.toMap()["id"].toString(), 0, 1000, 0), c.errorMessage());
    }
    QVariantMap snapshot() const { return c.editSequenceSnapshot(version); }
    EditSequenceDraft sequence() const
    {
        EditSequenceDraft result; QString error;
        require(decodeEditSequence(QJsonDocument(QJsonObject::fromVariantMap(snapshot()["sequence"].toMap())).toJson(), &result, &error), error);
        return result;
    }
    ProjectDraft draft() const
    { ProjectInfo project; ProjectDraft result; QString error; require(c.captureEditSequence(snapshot(), &project, &result, &error), error); return result; }
};
void presentationRules()
{
    Fixture f; auto sequence = f.sequence(); const auto original = sequence; const auto draft = f.draft(); QString error;
    const auto first = sequence.subtitleBindings[0].id, second = sequence.subtitleBindings[1].id;
    const auto digest = sequenceTimelineDigest(sequence);
    QByteArray encoded; EditSequenceDraft decoded;
    require(encodeEditSequence(sequence, &encoded, &error) && QJsonDocument::fromJson(encoded)["formatVersion"] == 2
        && decodeEditSequence(encoded, &decoded, &error) && decoded == sequence, "legacy defaults changed");
    require(setSequenceSubtitlePresentation(&sequence, second, true, -1, &error), error);
    auto selection = sequenceSubtitleSelection(draft, sequence, 0, 48000);
    auto active = activeSequenceSubtitles(selection, 5000000);
    require(active.size() == 2 && active[0].toMap()["text"] == "下方字幕" && active[1].toMap()["text"] == "上方字幕", "display order unchanged");
    require(setSequenceSubtitlePresentation(&sequence, first, false, 0, &error), error);
    selection = sequenceSubtitleSelection(draft, sequence, 0, 48000); active = activeSequenceSubtitles(selection, 5000000);
    require(active.size() == 1 && active[0].toMap()["bindingId"] == second && selection["hiddenBindings"] == 1
        && sequenceTimelineDigest(sequence) == digest && selection["staleBindings"] == 0, "hidden subtitle displayed or invalidated mapping");
    const auto changes = compareSequenceContents(original, sequence);
    require(changes.size() == 3, "unmodified subtitle visibility produced a false difference");
    require(encodeEditSequence(sequence, &encoded, &error) && QJsonDocument::fromJson(encoded)["formatVersion"] == 7
        && decodeEditSequence(encoded, &decoded, &error) && decoded == sequence, "presentation roundtrip");
    const auto saved = sequence;
    for (const int direction : {-2, 1, 2}) require(!setSequenceSubtitlePresentation(&sequence, first, true, direction, &error)
        && sequence == saved, "invalid move partially enabled hidden link");
    require(!setSequenceSubtitlePresentation(&sequence, id(), false, 0, &error) && sequence == saved, "unknown link changed sequence");
    for (const QJsonValue invalid : {QJsonValue(), QJsonValue(0), QJsonValue("false")}) {
        auto object = QJsonDocument::fromJson(encoded).object(); auto links = object["subtitleBindings"].toArray();
        auto link = links[0].toObject(); link["visible"] = invalid; links[0] = link; object["subtitleBindings"] = links;
        require(!decodeEditSequence(QJsonDocument(object).toJson(), &decoded, &error) && decoded == saved, "invalid visibility accepted");
    }
    auto future = QJsonDocument::fromJson(encoded).object(); future["formatVersion"] = 6;
    require(!decodeEditSequence(QJsonDocument(future).toJson(), &decoded, &error) && decoded == saved, "future field accepted in old format");
    require(setSequenceSubtitleBinding(draft, &sequence, first, original.subtitleBindings[0].trackId, 100, 900, 4800, &error)
        && !sequence.subtitleBindings[1].visible, "mapping confirmation enabled hidden subtitle");
    auto changedDraft = draft; changedDraft.subtitleTracks[0].revisionId = id();
    require(sequenceSubtitleSelection(changedDraft, sequence, 0, 48000)["staleBindings"] == 0, "hidden link participated in active mapping");
    require(setSequenceSubtitlePresentation(&sequence, first, true, 0, &error), error);
    selection = sequenceSubtitleSelection(changedDraft, sequence, 0, 48000);
    require(selection["staleBindings"] == 1 && selection["segments"].toList().size() == 1, "showing silently confirmed stale mapping");
    sequence = saved; sequence.groups = {{id(), id(), "字幕组", "overlay", {}, {first, second}}};
    EditSequenceDraft reused; QStringList notices;
    require(reuseSequenceGroup(sequence, sequence.groups[0].id, original, 30, &reused, &notices, &error), error);
    require(reused.subtitleBindings.size() == 4 && reused.subtitleBindings[2].visible && !reused.subtitleBindings[3].visible
        && reused.subtitleBindings[2].trackId == saved.subtitleBindings[0].trackId, "reuse lost visibility/order");
    std::cout << "PASS display order, hidden mapping, strict codec, preserved confirmation and grouped reuse\n";
}
void transactionsAndCopies()
{
    Fixture f; const auto initial = f.sequence(); const auto first = initial.subtitleBindings[0].id;
    const auto before = f.snapshot(); const auto history = f.c.editSequenceHistory(before);
    for (const auto* table : {"edit_sequence_versions", "edit_sequence_history"}) {
        database(f.dbPath, [&](auto& db) { sql(db, QString("CREATE TRIGGER reject_presentation BEFORE INSERT ON %1 BEGIN SELECT RAISE(ABORT,'controlled failure'); END").arg(table)); });
        require(!f.c.changeEditSequenceSubtitlePresentation(before, first, false, 1) && f.snapshot() == before
            && f.c.editSequenceHistory(before) == history, "failed save changed presentation or history");
        database(f.dbPath, [](auto& db) { sql(db, "DROP TRIGGER reject_presentation"); });
    }
    require(f.c.changeEditSequenceSubtitlePresentation(before, first, false, 1), f.c.errorMessage());
    const auto edited = f.sequence();
    require(!f.c.changeEditSequenceSubtitlePresentation(before, first, true, 0) && f.sequence() == edited, "stale edit accepted");
    const auto snapshot = f.snapshot(), savedHistory = f.c.editSequenceHistory(snapshot);
    require(f.c.changeEditSequenceSubtitlePresentation(snapshot, first, false, 0) && f.snapshot() == snapshot
        && f.c.editSequenceHistory(snapshot) == savedHistory, "no-op consumed history");
    require(f.c.undoEditSequence(snapshot), f.c.errorMessage());
    auto undo = f.sequence(); undo.revisionId = initial.revisionId; require(undo == initial, "undo changed mapping");
    require(f.c.redoEditSequence(f.snapshot()), f.c.errorMessage());
    auto redo = f.sequence(); redo.revisionId = edited.revisionId; require(redo == edited, "redo changed mapping");
    const auto copy = f.c.copyEditSequence(f.snapshot(), "独立副本"); require(!copy.isEmpty(), f.c.errorMessage());
    require(f.c.changeEditSequenceSubtitlePresentation(f.c.editSequenceSnapshot(copy), first, true, -1), f.c.errorMessage());
    require(!f.sequence().subtitleBindings.last().visible, "copy edit changed source");
    const auto saved = f.snapshot()["sequence"];
    require(f.c.closeProject() && f.c.openProject(f.path) && f.snapshot()["sequence"] == saved, "reopen lost presentation");
    require(f.c.duplicateEpisode(f.c.currentEpisodeId()), f.c.errorMessage());
    const auto links = f.c.editSequences()[0].toMap()["subtitleBindings"].toList();
    require(links.size() == 2 && links[0].toMap()["visible"].toBool() && !links[1].toMap()["visible"].toBool()
        && links[1].toMap()["id"] != first && links[1].toMap()["trackId"] != initial.subtitleBindings[0].trackId, "episode copy lost order/visibility/identity");
    f.c.retrySave(); QElapsedTimer wait; wait.start();
    while (f.c.saveStatus() != "saved" && wait.elapsed() < 5000) { QCoreApplication::processEvents(); QThread::msleep(2); }
    require(f.c.saveStatus() == "saved" && f.c.closeProject(), f.c.errorMessage());
    ProjectInfo restored; QString error; const auto package = f.root.filePath("package");
    require(ProjectPackageService::createPackage(f.info, package, ProjectPackageContents{}, &error)
        && ProjectPackageService::restorePackage(package, f.root.path(), &restored, &error), error);
    ProjectRepository repository; ProjectDraft draft;
    require(repository.setLibraryRoot(f.root.path(), &error) && repository.openProject(restored.path, &restored, &error)
        && repository.loadDraft(&draft, &error), error);
    bool matched = false;
    for (const auto& sequence : draft.editSequences) if (sequence.versionId == f.version) {
        require(sequence.subtitleBindings == edited.subtitleBindings, "package changed presentation"); matched = true;
    }
    require(matched, "package lost version");
    std::cout << "PASS transaction rollback, stale edit, no-op, history, version/episode copies, reopen and full package\n";
}
void migration()
{
    Fixture f; require(f.c.closeProject(), f.c.errorMessage()); QString content, history;
    database(f.dbPath, [&](auto& db) {
        sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=42"); content = scalar(db, "SELECT data_json FROM edit_sequence_versions");
        history = scalar(db, "SELECT data_json FROM edit_sequence_history");
    });
    require(f.c.openProject(f.path) && f.c.closeProject(), f.c.errorMessage());
    database(f.dbPath, [&](auto& db) { require(scalar(db, "PRAGMA user_version") == "64" && scalar(db, "SELECT data_json FROM edit_sequence_versions") == content
        && scalar(db, "SELECT data_json FROM edit_sequence_history") == history, "migration rewrote old JSON"); });
    const auto backups = QDir(QDir(f.path).filePath("backups/migrations")).entryInfoList({"before-schema-43-*.sqlite"}, QDir::Files);
    require(backups.size() == 1, "presentation backup absent");
    database(backups[0].absoluteFilePath(), [&](auto& db) { require(scalar(db, "PRAGMA user_version") == "42"
        && scalar(db, "SELECT data_json FROM edit_sequence_versions") == content, "backup changed original"); });
    require(f.c.openProject(f.path), f.c.errorMessage()); const auto first = f.sequence().subtitleBindings[0].id;
    require(f.c.changeEditSequenceSubtitlePresentation(f.snapshot(), first, false, 0) && f.c.closeProject(), f.c.errorMessage());
    database(f.dbPath, [](auto& db) { sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=42"); }); auto original = bytes(f.dbPath);
    require(!f.c.openProject(f.path) && bytes(f.dbPath) == original, "future presentation accepted in old database");
    database(f.dbPath, [](auto& db) { sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=43"); });
    require(f.c.openProject(f.path) && f.c.undoEditSequence(f.snapshot()) && f.c.closeProject(), f.c.errorMessage());
    database(f.dbPath, [](auto& db) { sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=42"); }); original = bytes(f.dbPath);
    require(!f.c.openProject(f.path) && bytes(f.dbPath) == original, "future presentation in history accepted");
    std::cout << "PASS v42 backup, unchanged old JSON and future format refusal in current/history\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir settings;
    QCoreApplication::setOrganizationName("SceneForgeSubtitlePresentationTests"); QCoreApplication::setApplicationName("Presentation");
    QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    try { presentationRules(); transactionsAndCopies(); migration(); return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
