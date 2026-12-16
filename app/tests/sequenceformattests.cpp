#include "../src/project/editsequenceformat.h"
#include "../src/project/editsequencecodec.h"
#include "../src/project/editsequencetiming.h"
#include "../src/project/projectcontroller.h"
#include "../src/project/projectpackageservice.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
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
QByteArray bytes(const QString& path)
{ QFile file(path); require(file.open(QIODevice::ReadOnly), file.errorString()); return file.readAll(); }
void database(const QString& path, const std::function<void(QSqlDatabase&)>& action)
{
    const auto name = id();
    { auto db = QSqlDatabase::addDatabase("QSQLITE", name); db.setDatabaseName(path);
      require(db.open(), db.lastError().text()); action(db); db.close(); }
    QSqlDatabase::removeDatabase(name);
}
void sql(QSqlDatabase& db, const QString& text)
{ QSqlQuery q(db); require(q.exec(text), q.lastError().text()); }
QString scalar(QSqlDatabase& db, const QString& text)
{ QSqlQuery q(db); require(q.exec(text) && q.next(), q.lastError().text()); return q.value(0).toString(); }
void restoreJson(QSqlDatabase& db, const QString& table, const QString& json)
{
    QSqlQuery q(db); q.prepare("UPDATE " + table + " SET data_json=?"); q.addBindValue(json);
    require(q.exec(), q.lastError().text());
}
EditSequenceDraft sequence()
{
    EditSequenceDraft s; s.sequenceId = id(); s.versionId = id(); s.revisionId = id(); s.episodeId = id();
    s.name = "规格样例"; s.language = "中文"; s.frameRate = {25, 1};
    SequenceVideoClip a; a.id = id(); a.source = {id(), QString(64, 'a'), id(), 0};
    a.sourceRate = {25, 1}; a.sourceFrameCount = 500; a.sourceIn = 17; a.sourceOut = 30; a.startFrame = 1;
    auto b = a; b.id = id(); b.sourceIn = 60; b.sourceOut = 73; b.startFrame = 14;
    auto c = a; c.id = id(); c.sourceIn = 100; c.sourceOut = 125; c.startFrame = 30;
    s.videoTracks = {{id(), "镜头", true, {a, b, c}}};
    SequenceAudioClip audio; audio.id = id(); audio.source = {id(), QString(64, 'b'), id(), 0};
    audio.sourceSampleRate = 44100; audio.sourceSampleCount = 100000; audio.sourceIn = 7; audio.sourceOut = 44007; audio.startSample = 123;
    s.audioTracks = {{id(), "对白", false, {audio}}};
    s.subtitleBindings = {{id(), id(), id(), QString(64, 'c'), 123, 523, 701}};
    return s;
}
void mappingAndCodec()
{
    const auto original = sequence(); QString error; QStringList notices; EditSequenceDraft changed;
    require(validateEditSequence(original, &error), error);
    require(planSequenceFormat(original, {1080, 1920, 1, {30000, 1001}}, &changed, &notices, &error), error);
    const auto& clips = changed.videoTracks[0].clips;
    // 独立算出的最近帧边界为 1、17、32、36、66；相邻切点不能因分别取整而重叠。
    require(clips[0].startFrame == 1 && sequenceVideoFrameCount(clips[0], changed.frameRate) == 16
        && clips[1].startFrame == 17 && sequenceVideoFrameCount(clips[1], changed.frameRate) == 15
        && clips[2].startFrame == 36 && sequenceVideoFrameCount(clips[2], changed.frameRate) == 30,
        "rate conversion lost shared boundaries or gap");
    for (int i = 0; i < clips.size(); ++i)
        require(clips[i].sourceIn == original.videoTracks[0].clips[i].sourceIn
            && clips[i].sourceOut == original.videoTracks[0].clips[i].sourceOut
            && clips[i].source == original.videoTracks[0].clips[i].source, "conversion changed native source range");
    require(changed.audioTracks == original.audioTracks && changed.subtitleBindings == original.subtitleBindings
        && changed.channels == 1 && notices.size() >= 4, "sample timing changed or format warning missing");
    QByteArray legacy, extended; EditSequenceDraft decoded;
    require(encodeEditSequence(original, &legacy, &error) && QJsonDocument::fromJson(legacy).object()["formatVersion"] == 2, error);
    require(encodeEditSequence(changed, &extended, &error) && QJsonDocument::fromJson(extended).object()["formatVersion"] == 4
        && decodeEditSequence(extended, &decoded, &error) && decoded == changed, "format 4 round-trip failed: " + error);
    auto invalid = QJsonDocument::fromJson(extended).object(); invalid.remove("channels");
    require(!decodeEditSequence(QJsonDocument(invalid).toJson(), &decoded, &error) && decoded == changed, "missing channels accepted or changed output");
    invalid = QJsonDocument::fromJson(extended).object(); invalid.insert("channels", true);
    require(!decodeEditSequence(QJsonDocument(invalid).toJson(), &decoded, &error), "boolean channels accepted");
    invalid = QJsonDocument::fromJson(extended).object(); invalid.insert("formatVersion", 2); invalid.remove("channels");
    require(!decodeEditSequence(QJsonDocument(invalid).toJson(), &decoded, &error), "legacy codec accepted future clip mapping");
    const auto before = changed; const auto warnings = notices;
    for (const auto format : {SequenceFormat{15, 1080, 2, {25, 1}}, SequenceFormat{1920, 1080, 3, {25, 1}},
                              SequenceFormat{1920, 1080, 2, {0, 1}}})
        require(!planSequenceFormat(original, format, &changed, &notices, &error) && changed == before && notices == warnings,
            "invalid format overwrote result");
    auto alias = original;
    require(!planSequenceFormat(alias, {1080, 1920, 1, {24, 1}}, &alias, &notices, &error) && alias == original, "preview mutated aliased source");
    auto shortClip = original; shortClip.videoTracks[0].clips = {original.videoTracks[0].clips[0]};
    shortClip.videoTracks[0].clips[0].sourceOut = 18;
    require(!planSequenceFormat(shortClip, {1920, 1080, 2, {1, 1}}, &changed, &notices, &error) && changed == before,
        "short clip silently disappeared at lower frame rate");
    auto maximum = original; maximum.videoTracks[0].clips = {original.videoTracks[0].clips[0]};
    maximum.videoTracks[0].clips[0].startFrame = 25LL * 86400 - 13;
    require(planSequenceFormat(maximum, {1920, 1080, 2, {50, 1}}, &changed, &notices, &error)
        && changed.videoTracks[0].clips[0].startFrame + sequenceVideoFrameCount(changed.videoTracks[0].clips[0], changed.frameRate) == 50LL * 86400,
        "24-hour boundary lost: " + error);
    std::cout << "PASS shared boundaries, gaps, native ranges, sample timing, codec, invalid/short/24-hour and unchanged failures\n";
}
void repeatedRates()
{
    using namespace sceneforge::media;
    require(frameAtBoundary({1, 60}, {30, 1}) == 1 && frameAtBoundary({-1, 60}, {30, 1}) == 0
        && frameAtBoundary({-17, 1000}, {30, 1}) == -1, "signed nearest half-frame rule wrong");
    require(frameAtBoundary({86400, 1}, {240240, 1001}) == 20736000
        && frameAtBoundary({86399999999999999LL, 1000000000000LL}, {240, 1}) == 20736000, "large exact boundary overflow");
    require(!validFrameBoundary({1, 0}) && !validFrameBoundary({2, 4})
        && !validFrameBoundary({0, 2}), "noncanonical boundary accepted");
    bool rejected = false;
    try { shiftFrameBoundary({1, 999999999989LL}, 1, {239, 1}); } catch (const std::exception&) { rejected = true; }
    require(rejected, "precision overflow silently rounded");
    const auto original = sequence(); auto current = original; QString error; QStringList warnings;
    for (int cycle = 0; cycle < 12; ++cycle) for (const auto rate : {FrameRate{12, 1}, FrameRate{50, 1},
        FrameRate{24000, 1001}, FrameRate{60000, 1001}, FrameRate{240, 1}, FrameRate{25, 1}}) {
        EditSequenceDraft next;
        require(planSequenceFormat(current, {1920, 1080, 2, rate}, &next, &warnings, &error), error);
        for (qsizetype i = 0; i < next.videoTracks[0].clips.size(); ++i) {
            const auto& expected = original.videoTracks[0].clips[i]; const auto& got = next.videoTracks[0].clips[i];
            require(got.startFrame == mapFramePosition(expected.startFrame, original.frameRate, rate, FrameRounding::Nearest)
                && got.startFrame + sequenceVideoFrameCount(got, rate) == mapFramePosition(expected.startFrame + expected.sourceOut - expected.sourceIn,
                    original.frameRate, rate, FrameRounding::Nearest), "repeated conversion accumulated drift");
        }
        require(next.audioTracks == original.audioTracks && next.subtitleBindings == original.subtitleBindings, "frame conversion changed sample timing");
        QByteArray bytes; require(encodeEditSequence(next, &bytes, &error) && decodeEditSequence(bytes, &current, &error), error);
    }
    auto moved = current; auto& clip = moved.videoTracks[0].clips.last(); const auto before = clip.startFrame;
    clip.startFrame += 2; moveSequenceVideoTiming(&clip, before, moved.frameRate);
    require(validSequenceVideoTiming(clip, moved.frameRate) && clip.timing->start == FrameBoundary{32, 25}, "move did not preserve exact boundary");
    auto corrupt = moved; corrupt.videoTracks[0].clips[0].timing->durationFrames += 20;
    require(!validateEditSequence(corrupt, &error), "timing anchor accepted implicit speed change");
    corrupt = moved; ++corrupt.videoTracks[0].clips[0].startFrame;
    require(!validateEditSequence(corrupt, &error), "mismatched displayed boundary accepted");
    QByteArray encoded; require(encodeEditSequence(moved, &encoded, &error), error);
    for (const auto field : {"startNumerator", "startDenominator", "durationFrames"}) {
        auto object = QJsonDocument::fromJson(encoded).object(); auto tracks = object["videoTracks"].toArray();
        auto track = tracks[0].toObject(); auto clips = track["clips"].toArray(); auto item = clips[0].toObject();
        auto timing = item["timing"].toObject(); timing[field] = true; item["timing"] = timing;
        clips[0] = item; track["clips"] = clips; tracks[0] = track; object["videoTracks"] = tracks;
        auto unchanged = moved;
        require(!decodeEditSequence(QJsonDocument(object).toJson(), &unchanged, &error) && unchanged == moved, "malformed timing modified destination");
    }
    std::cout << "PASS 72 rate changes with codec reload, stable cuts/gaps, exact move, signed/large arithmetic and invalid anchor rejection\n";
}
struct Fixture {
    QTemporaryDir root; ProjectController c; QString version, path, dbPath;
    Fixture() {
        require(c.setLibraryRoot(root.path()) && c.createProject("Format", {}, "series"), c.errorMessage());
        version = c.createEditSequence(c.editSequenceSnapshot(), "Original", "中文", 25, 1, 320, 180);
        require(!version.isEmpty(), c.errorMessage()); path = c.currentProjectPath(); dbPath = QDir(path).filePath("project.sqlite");
    }
    QVariantMap baseline() { return c.editSequenceSnapshot(version); }
};
QVariantMap settings()
{ return {{"width", 1080}, {"height", 1920}, {"channels", 1}, {"rateNumerator", 30000}, {"rateDenominator", 1001}}; }
void controllerAndPackages()
{
    Fixture f; auto& c = f.c; const auto baseline = f.baseline();
    const auto preview = c.previewEditSequenceFormat(baseline, settings());
    require(preview["ready"].toBool() && preview["aspect"] == "9:16" && preview["changes"].toList().size() >= 4
        && f.baseline() == baseline, "preview wrote content or lacks diff");
    require(!c.changeEditSequenceFormat(baseline, settings(), false) && f.baseline() == baseline, "unconfirmed format wrote content");
    for (const auto bad : {QVariant(true), QVariant(29.97), QVariant("nan")}) {
        auto values = settings(); values["rateNumerator"] = bad;
        require(!c.previewEditSequenceFormat(baseline, values)["ready"].toBool(), "invalid integer accepted");
    }
    auto values = settings(); values["unknown"] = 1;
    require(!c.changeEditSequenceFormat(baseline, values, true) && f.baseline() == baseline, "unknown setting accepted");
    require(c.copyEditSequenceWithFormat(baseline, "Unconfirmed", settings(), false).isEmpty()
        && c.copyEditSequenceWithFormat(baseline, "Bad format", values, true).isEmpty() && c.editSequences().size() == 1,
        "Invalid aspect fork created a partial version");
    const auto aspectCopy = c.copyEditSequenceWithFormat(baseline, "Portrait delivery", settings(), true);
    require(!aspectCopy.isEmpty(), c.errorMessage());
    const auto copiedFormat = c.editSequenceSnapshot(aspectCopy).value("sequence").toMap();
    require(copiedFormat.value("width").toInt() == 1080 && copiedFormat.value("height").toInt() == 1920
        && c.editSequenceSnapshot(f.version).value("sequence") == baseline.value("sequence")
        && c.compareEditSequenceVersion(c.editSequenceSnapshot(f.version), aspectCopy).value("ready").toBool(),
        "Aspect fork changed the source or could not be compared");
    const auto copy = c.copyEditSequence(f.baseline(), "Independent"); require(!copy.isEmpty(), c.errorMessage());
    const auto copySnapshot = c.editSequenceSnapshot(copy);
    const auto current = f.baseline();
    database(f.dbPath, [](auto& db) { sql(db, "CREATE TRIGGER fail_format BEFORE INSERT ON edit_sequence_versions BEGIN SELECT RAISE(ABORT,'controlled failure'); END"); });
    const auto history = c.editSequenceHistory(current);
    require(!c.changeEditSequenceFormat(current, settings(), true) && f.baseline() == current
        && c.editSequenceHistory(current) == history, "failed format changed sequence/history");
    database(f.dbPath, [](auto& db) { sql(db, "DROP TRIGGER fail_format"); });
    require(c.changeEditSequenceFormat(current, settings(), true), c.errorMessage());
    require(f.baseline()["sequence"].toMap()["channels"] == 1
        && c.editSequenceSnapshot(copy)["sequence"] == copySnapshot["sequence"], "format changed independent copy");
    require(!c.changeEditSequenceFormat(current, settings(), true), "stale window accepted");
    require(c.undoEditSequence(f.baseline()), c.errorMessage());
    require(!f.baseline()["sequence"].toMap().contains("channels"), "undo failed to restore legacy default format");
    require(c.redoEditSequence(f.baseline()) && c.closeProject() && c.openProject(f.path)
        && f.baseline()["sequence"].toMap()["channels"] == 1, c.errorMessage());
    ProjectInfo info; ProjectDraft draft; QString error;
    require(c.captureEditSequence(f.baseline(), &info, &draft, &error) && c.closeProject(), error);
    const auto package = f.root.filePath("format.sfpackage"); ProjectInfo restored;
    require(ProjectPackageService::createPackage(info, package, {}, &error)
        && ProjectPackageService::restorePackage(package, f.root.path(), &restored, &error)
        && c.openProject(restored.path), error);
    require(f.baseline()["sequence"].toMap()["channels"] == 1 && c.undoEditSequence(f.baseline()), c.errorMessage());
    require(c.closeProject() && c.openProject(f.path) && f.baseline()["sequence"].toMap()["channels"] == 1, "package undo changed original");
    const auto old = f.baseline();
    require(c.createEpisode("Other") && !c.previewEditSequenceFormat(old, settings())["ready"].toBool(), "cross-episode format accepted");
    std::cout << "PASS read-only preview, confirmation, strict values, atomic failure, independent copy, undo/redo, reopen and package\n";
}
void migration()
{
    Fixture f; auto& c = f.c;
    require(c.renameEditSequence(f.baseline(), "Historical format") && c.closeProject(), c.errorMessage());
    QString sequenceJson, historyJson;
    database(f.dbPath, [&](auto& db) {
        sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=38"); sequenceJson = scalar(db, "SELECT data_json FROM edit_sequence_versions");
        historyJson = scalar(db, "SELECT data_json FROM edit_sequence_history");
    });
    require(c.openProject(f.path) && c.closeProject(), c.errorMessage());
    database(f.dbPath, [&](auto& db) {
        require(scalar(db, "PRAGMA user_version") == "67" && scalar(db, "SELECT data_json FROM edit_sequence_versions") == sequenceJson
            && scalar(db, "SELECT data_json FROM edit_sequence_history") == historyJson, "migration rewrote old snapshots");
    });
    const auto backups = QDir(QDir(f.path).filePath("backups/migrations")).entryInfoList({"before-schema-39-*.sqlite"}, QDir::Files);
    require(backups.size() == 1, "missing format migration backup");
    database(backups[0].absoluteFilePath(), [&](auto& db) {
        require(scalar(db, "PRAGMA user_version") == "38" && scalar(db, "SELECT data_json FROM edit_sequence_history") == historyJson,
            "backup did not preserve old history");
    });
    for (int mode = 0; mode < 3; ++mode) {
        database(f.dbPath, [&](auto& db) {
            sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=38");
            if (mode == 0) sql(db, "UPDATE edit_sequence_versions SET data_json=json_set(data_json,'$.formatVersion',3,'$.channels',1)");
            if (mode == 1) sql(db, "UPDATE edit_sequence_history SET data_json=json_set(data_json,'$.entries[0].sequence.formatVersion',3,'$.entries[0].sequence.channels',1)");
            if (mode == 2) sql(db, "UPDATE edit_sequence_history SET data_json=json_set(data_json,'$.currentId','bad')");
        });
        const auto before = bytes(f.dbPath);
        require(!c.openProject(f.path) && bytes(f.dbPath) == before, "future format or corrupt history was migrated");
        database(f.dbPath, [&](auto& db) { restoreJson(db, "edit_sequence_versions", sequenceJson); restoreJson(db, "edit_sequence_history", historyJson); });
    }
    require(c.openProject(f.path) && c.undoEditSequence(f.baseline()), c.errorMessage());
    std::cout << "PASS v38 backup, byte-preserving migration, future current/history format and corruption rejection\n";
}

void deliveryReviewHistory()
{
    Fixture f; auto& c = f.c;
    const QVariantMap target{{"region", "中国"}, {"platform", "通用"}, {"contentType", "短视频"}};
    auto report = c.runDeliveryReview(f.baseline(), target);
    require(report.value("ready").toBool() && report.value("current").toBool()
        && report.value("fileLabelStatus") == "undetermined", "delivery review missing honest applicability state");
    QVariantMap ordinary, unknown;
    for (const auto& item : report.value("findings").toList()) {
        if (item.toMap().value("canIgnore").toBool()) ordinary = item.toMap();
        if (item.toMap().value("code") == "file_label_unknown") unknown = item.toMap();
    }
    const auto recordId = report.value("recordId").toString();
    require(!c.reviewDeliveryFinding(f.baseline(), target, recordId, ordinary.value("id").toString(), "ignored", ""), "empty ignore reason accepted");
    require(!c.reviewDeliveryFinding(f.baseline(), target, recordId, unknown.value("id").toString(), "ignored", "skip"), "unknown label dismissed as satisfied");
    require(c.reviewDeliveryFinding(f.baseline(), target, recordId, ordinary.value("id").toString(), "ignored", "人工检查后保留当前方案"), c.errorMessage());
    report = c.deliveryReviewWorkspace(f.baseline(), target);
    require(report.value("history").toList().size() == 2, "decision overwrote original evidence");
    require(!c.reviewDeliveryFinding(f.baseline(), target, recordId, ordinary.value("id").toString(), "addressed", "late"), "stale decision overwrote latest");
    auto changed = target; changed["region"] = "海外";
    auto stale = c.deliveryReviewWorkspace(f.baseline(), changed);
    require(!stale.value("current").toBool() && stale.value("history").toList().size() == 2, "region change left old conclusion current");
    require(c.runDeliveryReview(f.baseline(), changed).value("current").toBool()
        && !c.deliveryReviewWorkspace(f.baseline(), target).value("current").toBool(), "older target resurrected after new review");
    changed["requiredFileLabel"] = true;
    report = c.runDeliveryReview(f.baseline(), changed);
    require(report.value("blocked").toBool(), "required file labeling did not block unsupported output");
    for (const auto& item : report.value("findings").toList()) if (item.toMap().value("code") == "file_label_required")
        require(!c.reviewDeliveryFinding(f.baseline(), changed, report.value("recordId").toString(), item.toMap().value("id").toString(), "addressed", "pretend"), "required labeling bypassed");
    require(c.closeProject() && c.openProject(f.path), c.errorMessage());
    report = c.deliveryReviewWorkspace(f.baseline(), changed);
    require(report.value("current").toBool() && report.value("blocked").toBool() && report.value("history").toList().size() == 4, "review history did not persist");
    require(c.renameEditSequence(f.baseline(), "New revision"), c.errorMessage());
    require(!c.deliveryReviewWorkspace(f.baseline(), changed).value("current").toBool(), "new revision reused old label conclusion");
    QVariantMap prefs{{"customPresets", QVariantList{QVariantMap{{"id", "custom-test"}, {"label", "Package preset"}}}},
        {"disabledPresets", QStringList{"douyin-cn"}}};
    require(c.saveDeliveryPreferences(prefs), c.errorMessage());
    ProjectInfo info; ProjectDraft draft; QString error;
    require(c.captureEditSequence(f.baseline(), &info, &draft, &error) && c.closeProject(), error);
    const auto package = f.root.filePath("delivery.sfpackage"); ProjectInfo restored;
    require(ProjectPackageService::createPackage(info, package, ProjectPackageContents{}, &error)
        && ProjectPackageService::restorePackage(package, f.root.path(), &restored, &error)
        && c.openProject(restored.path), error);
    require(c.deliveryPreferences().value("customPresets") == prefs.value("customPresets")
        && c.deliveryPreferences().value("disabledPresets").toStringList() == QStringList{"douyin-cn"}, "delivery presets lost in full package recovery");
    std::cout << "PASS delivery evidence, non-bypassable label state, reasons, target/revision invalidation and reopen\n";
}
void deliverySourceInvalidation()
{
    Fixture f; auto& c = f.c;
    QVariantMap target{{"region", "CN"}, {"platform", "Fixture platform"}, {"contentType", "short"}};
    require(c.runDeliveryReview(f.baseline(), target).value("current").toBool(), c.errorMessage());
    for (const auto& field : {"platform", "contentType", "labelRequirementSource"}) {
        target[field] = "Changed value";
        const auto stale = c.deliveryReviewWorkspace(f.baseline(), target);
        require(!stale.value("current").toBool() && !stale.value("history").toList().isEmpty(), "target change kept old conclusion");
        require(c.runDeliveryReview(f.baseline(), target).value("current").toBool(), c.errorMessage());
    }
    const auto key = "sequence:" + f.version;
    const auto snapshot = c.trustAssetSnapshot(key);
    auto rights = snapshot.value("asset").toMap().value("userDeclaration").toMap(); rights["origin"] = "ai_assisted";
    require(c.saveTrustRights(snapshot, rights), c.errorMessage());
    auto stale = c.deliveryReviewWorkspace(f.baseline(), target);
    require(!stale.value("current").toBool() && stale.value("labels").toMap().value("knownAi").toBool(), "source origin change kept review");
    require(c.runDeliveryReview(f.baseline(), target).value("current").toBool(), c.errorMessage());
    const auto copy = c.copyEditSequence(f.baseline(), "New target version"); require(!copy.isEmpty(), c.errorMessage());
    require(!c.deliveryReviewWorkspace(c.editSequenceSnapshot(copy), target).value("current").toBool(), "version inherited another review");
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir config;
    QCoreApplication::setOrganizationName("SceneForgeSequenceFormatTests"); QCoreApplication::setApplicationName("Format");
    QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, config.path());
    try { mappingAndCodec(); repeatedRates(); controllerAndPackages(); migration(); deliveryReviewHistory(); deliverySourceInvalidation(); }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
    return 0;
}
