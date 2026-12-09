#include "../src/project/sequencegroups.h"
#include "../src/project/sequencesubtitles.h"
#include "../src/project/editsequencecodec.h"
#include "../src/project/editsequencestructure.h"
#include "../src/project/projectcontroller.h"
#include "../src/project/projectpackageservice.h"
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
    { auto db = QSqlDatabase::addDatabase("QSQLITE", name); db.setDatabaseName(path); require(db.open(), db.lastError().text()); action(db); db.close(); }
    QSqlDatabase::removeDatabase(name);
}
void sql(QSqlDatabase& db, const QString& statement) { QSqlQuery q(db); require(q.exec(statement), q.lastError().text()); }
QString scalar(QSqlDatabase& db, const QString& statement)
{ QSqlQuery q(db); require(q.exec(statement) && q.next(), q.lastError().text()); return q.value(0).toString(); }
QByteArray bytes(const QString& path) { QFile f(path); require(f.open(QIODevice::ReadOnly), f.errorString()); return f.readAll(); }
EditSequenceDraft read(const QVariantMap& snapshot)
{
    EditSequenceDraft sequence; QString error;
    require(decodeEditSequence(QJsonDocument(QJsonObject::fromVariantMap(snapshot["sequence"].toMap())).toJson(), &sequence, &error), error); return sequence;
}
struct Fixture {
    QTemporaryDir root; ProjectController c; ProjectInfo info; ProjectDraft draft;
    EditSequenceDraft source, target; QString dbPath;
    explicit Fixture(int segments = 1)
    {
        ProjectRepository repository; QString error;
        require(repository.setLibraryRoot(root.path(), &error) && repository.createProject("跨集复用", {}, "series", &info, &error)
            && repository.loadDraft(&draft, &error), error);
        draft.episodes[0].title = "第一集";
        EpisodeDraft other; other.id = id(); other.title = "第二集"; other.sortOrder = 1; draft.episodes.append(other);
        source.sequenceId = id(); source.versionId = id(); source.revisionId = id(); source.episodeId = draft.episodes[0].id;
        source.name = "中文原版"; source.language = "中文"; source.frameRate = {25, 1};
        SubtitleTrackDraft track; track.id = id(); track.episodeId = source.episodeId; track.language = source.language; track.revisionId = id();
        for (int i = 0; i < segments; ++i) {
            SubtitleSegmentDraft segment; segment.id = id(); segment.revisionId = id(); segment.dialogueId = id(); segment.candidateId = id();
            segment.text = "原语言字幕"; segment.startMilliseconds = i; segment.endMilliseconds = i + 1000; track.segments.append(segment);
        }
        draft.subtitleTracks = {track};
        require(setSequenceSubtitleBinding(draft, &source, {}, track.id, 0, segments + 999, 17, &error), error);
        source.groups = {{id(), id(), "片头字幕", "overlay", {}, {source.subtitleBindings[0].id}}};
        target.sequenceId = id(); target.versionId = id(); target.revisionId = id(); target.episodeId = other.id;
        target.name = "英文版"; target.language = "English"; target.frameRate = {30000, 1001};
        draft.editSequences = {source, target}; require(repository.saveDraft(draft, &error), error); repository.closeProject();
        dbPath = QDir(info.path).filePath("project.sqlite");
        require(c.setLibraryRoot(root.path()) && c.openProject(info.path) && c.selectEpisode(target.episodeId), c.errorMessage());
    }
    QVariantMap snapshot() const { return c.editSequenceSnapshot(target.versionId); }
    bool apply(const QString& frame = "30", bool confirmed = true)
    { return c.applyReuseEditSequenceGroup(snapshot(), source.versionId, source.groups[0].id, frame, confirmed); }
};
void scopeAndCodec()
{
    Fixture f; QString error; QStringList notices; EditSequenceDraft reused;
    require(reuseSequenceGroup(f.source, f.source.groups[0].id, f.target, 30, &reused, &notices, &error), error);
    const auto link = reused.subtitleBindings[0];
    require(link.origin == std::optional<SequenceSubtitleOrigin>{{f.source.episodeId, "中文"}}
        && link.trackId == f.source.subtitleBindings[0].trackId && link.startSample == 48065
        && link.timelineDigest == QString(64, '0'), "scope, source, frame/sample offset or confirmation changed");
    require(sequenceSubtitleSelection(f.draft, reused, 0, 96000)["staleBindings"] == 1, "cross-episode mapping silently confirmed");
    require(setSequenceSubtitleBinding(f.draft, &reused, link.id, link.trackId, 0, 1000, link.startSample, &error), error);
    auto selection = sequenceSubtitleSelection(f.draft, reused, 0, 96000); auto segment = selection["segments"].toList()[0].toMap();
    require(selection["staleBindings"] == 0 && segment["text"] == "原语言字幕" && segment["sourceLanguage"] == "中文"
        && segment["sourceEpisodeId"] == f.source.episodeId && segment["warning"].toString().contains("未自动翻译"), "original subtitle replaced or hidden");
    const auto saved = reused;
    require(!setSequenceSubtitleBinding(f.draft, &reused, {}, link.trackId, 0, 1000, 0, &error) && reused == saved, "implicit foreign subtitle selection allowed");
    auto changed = f.draft; changed.subtitleTracks[0].language = "日本語";
    require(sequenceSubtitleSelection(changed, reused, 0, 96000)["staleBindings"] == 1, "scope change without revision was ignored");
    changed = f.draft; changed.subtitleTracks[0].episodeId = f.target.episodeId;
    require(sequenceSubtitleSelection(changed, reused, 0, 96000)["staleBindings"] == 1, "episode change ignored");
    changed = f.draft; auto replacement = changed.subtitleTracks[0]; replacement.id = id(); changed.subtitleTracks = {replacement};
    require(sequenceSubtitleSelection(changed, reused, 0, 96000)["staleBindings"] == 1, "same-content subtitle substituted");
    QByteArray encoded; EditSequenceDraft decoded;
    require(encodeEditSequence(reused, &encoded, &error) && QJsonDocument::fromJson(encoded)["formatVersion"] == 8
        && decodeEditSequence(encoded, &decoded, &error) && decoded == reused, "cross-source codec");
    const auto original = QJsonDocument::fromJson(encoded).object();
    for (const QJsonValue scope : {QJsonValue("foreign"), QJsonValue(QJsonObject{{"episodeId", "bad"}, {"language", "中文"}}),
        QJsonValue(QJsonObject{{"episodeId", f.source.episodeId}})}) {
        auto broken = original; auto links = broken["subtitleBindings"].toArray(); auto item = links[0].toObject();
        item["origin"] = scope; links[0] = item; broken["subtitleBindings"] = links;
        require(!decodeEditSequence(QJsonDocument(broken).toJson(), &decoded, &error) && decoded == reused, "invalid scope accepted");
    }
    auto broken = original; broken["formatVersion"] = 7;
    require(!decodeEditSequence(QJsonDocument(broken).toJson(), &decoded, &error) && decoded == reused, "future origin accepted by legacy format");
    EditSequenceDraft third = f.target; third.versionId = id(); third.episodeId = id(); third.language = "日本語";
    EditSequenceDraft twice;
    require(reuseSequenceGroup(reused, reused.groups[0].id, third, 60, &twice, &notices, &error)
        && twice.subtitleBindings[0].origin == reused.subtitleBindings[0].origin, "second reuse changed original language/episode");
    std::cout << "PASS cross-scope reuse, explicit mapping, stable original language, strict codec and repeated reuse\n";
}
void transactionsAndCopies()
{
    Fixture f; const auto empty = f.snapshot(); const auto original = f.source;
    const auto choices = f.c.editSequenceGroups(empty)["reusable"].toList();
    require(choices.size() == 1 && choices[0].toMap()["episodeId"] == original.episodeId
        && choices[0].toMap()["language"] == "中文" && choices[0].toMap()["label"].toString().contains("第一集"), "foreign group not discoverable");
    auto preview = f.c.previewReuseEditSequenceGroup(empty, original.versionId, original.groups[0].id, "30");
    require(preview["ready"].toBool() && preview["notices"].toStringList().join('\n').contains("不自动翻译"), "scope notices missing");
    require(!f.apply("30", false) && f.snapshot() == empty, "unconfirmed cross reuse committed");
    const auto history = f.c.editSequenceHistory(empty);
    for (const auto* table : {"edit_sequence_versions", "edit_sequence_history"}) {
        database(f.dbPath, [&](auto& db) { sql(db, QString("CREATE TRIGGER reject_cross_reuse BEFORE INSERT ON %1 BEGIN SELECT RAISE(ABORT,'controlled'); END").arg(table)); });
        require(!f.apply() && f.snapshot() == empty && f.c.editSequenceHistory(empty) == history, "cross reuse failure changed state/history");
        database(f.dbPath, [](auto& db) { sql(db, "DROP TRIGGER reject_cross_reuse"); });
    }
    require(f.apply(), f.c.errorMessage()); auto reused = read(f.snapshot());
    const auto group = f.c.editSequenceGroups(f.snapshot())["groups"].toList()[0].toMap();
    require(group["uses"].toList().size() == 2, "cross-version use scope missing");
    require(f.c.undoEditSequence(f.snapshot()) && read(f.snapshot()).subtitleBindings.isEmpty()
        && f.c.redoEditSequence(f.snapshot()), f.c.errorMessage());
    const auto link = read(f.snapshot()).subtitleBindings[0];
    require(f.c.bindEditSequenceSubtitles(f.snapshot(), link.id, link.trackId, 0, 1000, double(link.startSample)), f.c.errorMessage());
    reused = read(f.snapshot()); require(f.c.closeProject() && f.c.openProject(f.info.path) && f.c.selectEpisode(f.target.episodeId), f.c.errorMessage());
    require(read(f.snapshot()) == reused, "reopen lost cross reference");
    require(f.c.selectEpisode(original.episodeId) && read(f.c.editSequenceSnapshot(original.versionId)) == original, "source version changed");
    require(f.c.selectEpisode(f.target.episodeId), f.c.errorMessage()); const auto stale = f.snapshot();
    require(f.c.selectEpisode(original.episodeId) && f.c.renameEditSequence(f.c.editSequenceSnapshot(original.versionId), "来源已改名")
        && f.c.selectEpisode(f.target.episodeId), f.c.errorMessage());
    require(!f.c.applyReuseEditSequenceGroup(stale, original.versionId, original.groups[0].id, "30", true), "source update did not invalidate old preview");
    require(f.c.duplicateEpisode(f.target.episodeId), f.c.errorMessage());
    const auto copy = read(f.c.editSequenceSnapshot(f.c.editSequences()[0].toMap()["versionId"].toString()));
    require(copy.subtitleBindings[0].trackId == link.trackId && copy.subtitleBindings[0].origin == link.origin
        && copy.subtitleBindings[0].timelineDigest == QString(64, '0'), "episode copy changed external origin or kept old confirmation");
    f.c.retrySave(); QElapsedTimer wait; wait.start();
    while (f.c.saveStatus() != "saved" && wait.elapsed() < 5000) { QCoreApplication::processEvents(); QThread::msleep(2); }
    require(f.c.saveStatus() == "saved" && f.c.closeProject(), f.c.errorMessage());
    QString error; ProjectInfo restored; const auto package = f.root.filePath("package");
    require(ProjectPackageService::createPackage(f.info, package, ProjectPackageContents{}, &error)
        && ProjectPackageService::restorePackage(package, f.root.path(), &restored, &error), error);
    ProjectRepository repository; ProjectDraft draft;
    require(repository.setLibraryRoot(f.root.path(), &error) && repository.openProject(restored.path, &restored, &error)
        && repository.loadDraft(&draft, &error), error);
    bool found = false;
    for (const auto& sequence : draft.editSequences) if (sequence.versionId == reused.versionId) { require(sequence == reused, "package changed cross scope"); found = true; }
    require(found, "package lost target");
    std::cout << "PASS discovery, notices, confirmation, rollback, history, source changes, episode copy, reopen and package\n";
}
void workloadAndMigration()
{
    { Fixture large(5001); require(large.apply(), large.c.errorMessage()); const auto before = large.snapshot();
      require(!large.c.previewReuseEditSequenceGroup(before, large.source.versionId, large.source.groups[0].id, "90")["ready"].toBool()
        && !large.apply("90") && large.snapshot() == before, "external subtitle workload bypassed limit"); }
    Fixture f; require(f.c.closeProject(), f.c.errorMessage()); QString content, history;
    database(f.dbPath, [&](auto& db) { sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=43");
        content = scalar(db, "SELECT group_concat(data_json,'|') FROM edit_sequence_versions"); history = scalar(db, "SELECT group_concat(data_json,'|') FROM edit_sequence_history"); });
    require(f.c.openProject(f.info.path) && f.c.closeProject(), f.c.errorMessage());
    database(f.dbPath, [&](auto& db) { require(scalar(db, "PRAGMA user_version") == "64"
        && scalar(db, "SELECT group_concat(data_json,'|') FROM edit_sequence_versions") == content
        && scalar(db, "SELECT group_concat(data_json,'|') FROM edit_sequence_history") == history, "migration rewrote old JSON"); });
    const auto backups = QDir(QDir(f.info.path).filePath("backups/migrations")).entryInfoList({"before-schema-44-*.sqlite"}, QDir::Files);
    require(backups.size() == 1, "scope migration backup absent");
    database(backups[0].absoluteFilePath(), [&](auto& db) { require(scalar(db, "PRAGMA user_version") == "43"
        && scalar(db, "SELECT group_concat(data_json,'|') FROM edit_sequence_versions") == content, "backup changed source"); });
    require(f.c.openProject(f.info.path) && f.c.selectEpisode(f.target.episodeId) && f.apply() && f.c.closeProject(), f.c.errorMessage());
    database(f.dbPath, [](auto& db) { sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=43"); }); auto old = bytes(f.dbPath);
    require(!f.c.openProject(f.info.path) && bytes(f.dbPath) == old, "future scope accepted in old database");
    database(f.dbPath, [](auto& db) { sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=44"); });
    require(f.c.openProject(f.info.path) && f.c.selectEpisode(f.target.episodeId) && f.c.undoEditSequence(f.snapshot()) && f.c.closeProject(), f.c.errorMessage());
    database(f.dbPath, [](auto& db) { sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=43"); }); old = bytes(f.dbPath);
    require(!f.c.openProject(f.info.path) && bytes(f.dbPath) == old, "future scope in history accepted");
    std::cout << "PASS external subtitle workload, schema backup and current/history future field refusal\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir settings;
    QCoreApplication::setOrganizationName("SceneForgeCrossReuseTests"); QCoreApplication::setApplicationName("CrossReuse");
    QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    try { scopeAndCodec(); transactionsAndCopies(); workloadAndMigration(); return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
