#include "../src/project/editsequencecodec.h"
#include "../src/project/editsequenceformat.h"
#include "../src/project/projectcontroller.h"
#include "../src/project/projectpackageservice.h"
#include "../src/project/sequencegroups.h"
#include "../src/project/sequencesubtitles.h"
#include "../src/project/graphicanimationcodec.h"
#include "../src/project/sequencegraphictiming.h"
#include "../src/project/sequencecliprange.h"
#include "../src/project/sequencecut.h"
#include "../src/project/sequencehandles.h"
#include "../src/media/sequencegraphicrender.h"
#include <QDir>
#include <QFile>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSettings>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QUuid>
#include <functional>
#include <iostream>
#include <limits>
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
    { auto db = QSqlDatabase::addDatabase("QSQLITE", name); db.setDatabaseName(path);
      require(db.open(), db.lastError().text()); action(db); db.close(); }
    QSqlDatabase::removeDatabase(name);
}
void sql(QSqlDatabase& db, const QString& query)
{ QSqlQuery q(db); require(q.exec(query), q.lastError().text()); }
QString scalar(QSqlDatabase& db, const QString& query)
{ QSqlQuery q(db); require(q.exec(query) && q.next(), q.lastError().text()); return q.value(0).toString(); }
QByteArray bytes(const QString& path)
{ QFile f(path); require(f.open(QIODevice::ReadOnly), f.errorString()); return f.readAll(); }
EditSequenceDraft read(const QVariantMap& snapshot)
{
    EditSequenceDraft sequence; QString error;
    require(decodeEditSequence(QJsonDocument(QJsonObject::fromVariantMap(snapshot["sequence"].toMap())).toJson(), &sequence, &error), error);
    return sequence;
}
QVariantMap values(const QString& kind = "rectangle")
{
    return {{"alignment", "center"}, {"bold", false}, {"color", "#FFFF0000"}, {"end", "43"},
        {"fontFamily", kind == "text" ? QFontDatabase::systemFont(QFontDatabase::GeneralFont).family() : QString{}},
        {"fontSize", .08}, {"height", .5}, {"kind", kind}, {"mode", "frames"}, {"name", "片头"},
        {"start", "17"}, {"text", kind == "text" ? QString("标题 <plain>") : QString{}}, {"width", .5}, {"x", .1}, {"y", .1}};
}
struct Fixture {
    QTemporaryDir root; ProjectController c; QString path, version, dbPath, track;
    Fixture() {
        require(c.setLibraryRoot(root.path()) && c.createProject("图形测试", {}, "series"), c.errorMessage());
        version = c.createEditSequence(c.editSequenceSnapshot(), "原版", "中文", 25, 1, 320, 180);
        require(!version.isEmpty(), c.errorMessage()); path = c.currentProjectPath(); dbPath = QDir(path).filePath("project.sqlite");
    }
    QVariantMap snapshot() { return c.editSequenceSnapshot(version); }
    EditSequenceDraft sequence() { return read(snapshot()); }
    void add() {
        require(c.addEditSequenceTrack(snapshot(), "graphic", "标题轨"), c.errorMessage()); track = sequence().graphicTracks[0].id;
        require(c.saveEditSequenceGraphic(snapshot(), track, {}, values()), c.errorMessage());
    }
};
void codecAndBoundaries()
{
    Fixture f; f.add(); const auto original = f.sequence(); QString error; QByteArray encoded;
    require(encodeEditSequence(original, &encoded, &error), error);
    const auto json = QJsonDocument::fromJson(encoded).object();
    require(json["formatVersion"].toInt() == 9 && read({{"sequence", json.toVariantMap()}}) == original, "graphics roundtrip");
    const auto reject = [&](const QJsonObject& malformed) {
        auto output = original;
        require(!decodeEditSequence(QJsonDocument(malformed).toJson(), &output, &error) && output == original, "malformed graphics accepted or changed output");
    };
    auto legacy = json; legacy["formatVersion"] = 8; reject(legacy);
    const auto tracks = json["graphicTracks"].toArray(); const auto track = tracks[0].toObject();
    const auto clips = track["clips"].toArray(); const auto clip = clips[0].toObject();
    for (const auto& field : clip.keys()) {
        auto c = clip; c.remove(field); auto cs = clips; cs[0] = c; auto t = track; t["clips"] = cs; auto ts = tracks; ts[0] = t;
        auto bad = json; bad["graphicTracks"] = ts; reject(bad);
    }
    for (const auto& pair : QList<QPair<QString, QJsonValue>>{{"bold", "false"}, {"x", "0.1"}, {"width", 0},
            {"color", "red"}, {"kind", "unknown"}, {"id", original.videoTracks[0].id}, {"extra", true}, {"text", "unused"}}) {
        auto c = clip; c[pair.first] = pair.second; auto cs = clips; cs[0] = c; auto t = track; t["clips"] = cs; auto ts = tracks; ts[0] = t;
        auto bad = json; bad["graphicTracks"] = ts; reject(bad);
    }
    auto changed = original; auto duplicate = changed.graphicTracks[0].clips[0]; duplicate.id = id(); changed.graphicTracks[0].clips.append(duplicate);
    require(!validateEditSequence(changed, &error), "same-track overlap accepted");
    changed = original; changed.graphicTracks[0].clips[0].x = std::numeric_limits<double>::infinity();
    require(!validateEditSequence(changed, &error), "infinite geometry accepted");
    changed = original;
    for (const auto rate : {media::FrameRate{12, 1}, {30000, 1001}, {25, 1}}) {
        EditSequenceDraft next; QStringList notices;
        require(planSequenceFormat(changed, {320, 180, 2, rate}, &next, &notices, &error), error);
        require(next.graphicTracks == original.graphicTracks, "format conversion quantized exact graphics"); changed = next;
    }
    std::cout << "PASS strict graphics codec, overlap rejection and exact time boundaries\n";
}
void editsAndPersistence()
{
    Fixture f; f.add(); auto& c = f.c; const auto clipId = f.sequence().graphicTracks[0].clips[0].id;
    const auto stale = f.snapshot(); auto title = values("text");
    require(c.saveEditSequenceGraphic(f.snapshot(), f.track, clipId, title), c.errorMessage());
    require(!c.saveEditSequenceGraphic(stale, f.track, clipId, values()) && !c.editSequenceGraphics(stale)["ready"].toBool(), "stale window accepted");
    const auto original = f.sequence(); const auto history = c.editSequenceHistory(f.snapshot());
    for (const auto table : {"edit_sequence_versions", "edit_sequence_history"}) {
        database(f.dbPath, [&](auto& db) { sql(db, QString("CREATE TRIGGER graphics_failure BEFORE INSERT ON %1 BEGIN SELECT RAISE(ABORT,'controlled failure'); END").arg(table)); });
        require(!c.removeEditSequenceClip(f.snapshot(), clipId, true) && f.sequence() == original
            && c.editSequenceHistory(f.snapshot()) == history, "save failure consumed graphics or history");
        database(f.dbPath, [](auto& db) { sql(db, "DROP TRIGGER graphics_failure"); });
    }
    auto bad = title; bad["bold"] = "true";
    require(!c.saveEditSequenceGraphic(f.snapshot(), f.track, clipId, bad) && f.sequence() == original, "invalid bool accepted");
    require(c.changeEditSequenceTrack(f.snapshot(), f.track, "隐藏标题", false, 0) && !f.sequence().graphicTracks[0].visible, c.errorMessage());
    require(c.undoEditSequence(f.snapshot()) && f.sequence().graphicTracks == original.graphicTracks, "visibility undo");
    require(c.addEditSequenceTrack(f.snapshot(), "graphic", "上层"), c.errorMessage());
    require(c.changeEditSequenceTrack(f.snapshot(), f.track, "移到上层", true, 1) && f.sequence().graphicTracks.last().id == f.track, "layer reorder");
    require(c.saveEditSequenceGroup(f.snapshot(), {}, {{"name", "片头单元"}, {"kind", "overlay"}, {"sourceId", ""}, {"memberIds", QVariantList{clipId}}}, true), c.errorMessage());
    const auto source = f.sequence(); auto target = source; target.graphicTracks.clear(); target.groups.clear(); target.frameRate = {30000, 1001};
    EditSequenceDraft reused; QStringList notices; QString error;
    require(reuseSequenceGroup(source, source.groups[0].id, target, 60, &reused, &notices, &error), error);
    const auto& reusedClip = reused.graphicTracks[0].clips[0];
    require(reusedClip.id != clipId && reusedClip.text == source.graphicTracks.last().clips[0].text
        && media::frameAtBoundary(reusedClip.start, target.frameRate) == 60 && reused.groups[0].memberIds == QStringList{reusedClip.id}, "reuse lost graphic identity or time");
    const auto copyId = c.copyEditSequence(f.snapshot(), "独立片头"); require(!copyId.isEmpty(), c.errorMessage());
    const auto copied = c.editSequenceSnapshot(copyId)["sequence"];
    require(!c.removeEditSequenceClip(f.snapshot(), clipId, false), "unconfirmed deletion");
    require(c.removeEditSequenceClip(f.snapshot(), clipId, true) && f.sequence().groups[0].memberIds.isEmpty(), "group not pruned");
    require(c.undoEditSequence(f.snapshot()) && f.sequence().graphicTracks == source.graphicTracks
        && c.editSequenceSnapshot(copyId)["sequence"] == copied, "undo changed independent copy");
    const auto before = f.sequence();
    require(c.closeProject() && c.openProject(f.path) && f.sequence() == before, "reopen lost graphics");
    ProjectInfo info; ProjectDraft draft;
    require(c.captureEditSequence(f.snapshot(), &info, &draft, &error) && c.closeProject(), error);
    const auto package = f.root.filePath("graphics.sfpackage"); ProjectInfo restored;
    require(ProjectPackageService::createPackage(info, package, {}, &error)
        && ProjectPackageService::restorePackage(package, f.root.path(), &restored, &error)
        && c.openProject(restored.path) && f.sequence() == before, error + c.errorMessage());
    require(c.redoEditSequence(f.snapshot()) && f.sequence().groups[0].memberIds.isEmpty(), "package lost redo history");
    std::cout << "PASS atomic edits, layers, groups, independent reuse, undo/redo, reopen and package\n";
}
void migration()
{
    Fixture f; require(f.c.closeProject(), f.c.errorMessage()); QString content, history;
    database(f.dbPath, [&](auto& db) {
        sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=44"); content = scalar(db, "SELECT data_json FROM edit_sequence_versions"); history = scalar(db, "SELECT data_json FROM edit_sequence_history");
    });
    require(f.c.openProject(f.path) && f.c.closeProject(), f.c.errorMessage());
    database(f.dbPath, [&](auto& db) {
        require(scalar(db, "PRAGMA user_version") == "64" && scalar(db, "SELECT data_json FROM edit_sequence_versions") == content
            && scalar(db, "SELECT data_json FROM edit_sequence_history") == history, "migration rewrote old JSON");
    });
    const auto backups = QDir(QDir(f.path).filePath("backups/migrations")).entryInfoList({"before-schema-45-*.sqlite"}, QDir::Files);
    require(backups.size() == 1, "migration backup missing");
    database(backups[0].absoluteFilePath(), [&](auto& db) { require(scalar(db, "PRAGMA user_version") == "44" && scalar(db, "SELECT data_json FROM edit_sequence_versions") == content, "backup changed old data"); });
    require(f.c.openProject(f.path), f.c.errorMessage()); f.add(); require(f.c.closeProject(), f.c.errorMessage());
    database(f.dbPath, [](auto& db) { sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=44"); }); auto before = bytes(f.dbPath);
    require(!f.c.openProject(f.path) && bytes(f.dbPath) == before, "future current graphics accepted or DB changed");
    database(f.dbPath, [](auto& db) { sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=45"); });
    require(f.c.openProject(f.path) && f.c.undoEditSequence(f.snapshot()) && f.c.undoEditSequence(f.snapshot()) && f.c.closeProject(), f.c.errorMessage());
    database(f.dbPath, [](auto& db) { sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=44"); }); before = bytes(f.dbPath);
    require(!f.c.openProject(f.path) && bytes(f.dbPath) == before, "future historical graphics accepted");
    std::cout << "PASS v44 backup, old bytes retained and future graphics rejection\n";
}
void actualPixels()
{
    Fixture f; f.add(); auto sequence = f.sequence(); auto& rectangle = sequence.graphicTracks[0].clips[0];
    rectangle.start = {0, 1}; rectangle.end = {1, 1}; rectangle.x = .25; rectangle.y = .25; rectangle.width = .5; rectangle.height = .5;
    auto circle = rectangle; circle.id = id(); circle.kind = "ellipse"; circle.color = "#800000FF";
    sequence.graphicTracks.append({id(), "半透明上层", true, {circle}}); QString error;
    const auto render = [&](qint64 position) {
        QImage black(100, 100, QImage::Format_RGBA64); black.fill(Qt::black);
        media::SequenceVideoFrame frame{position, 100, 100, QByteArray(reinterpret_cast<const char*>(black.constBits()), black.sizeInBytes())};
        require(media::compositeSequenceGraphics(sequence, &frame, &error), error);
        return QImage(reinterpret_cast<const uchar*>(frame.rgba64.constData()), 100, 100, 800, QImage::Format_RGBA64).copy();
    };
    auto image = render(0); auto center = image.pixelColor(50, 50);
    require(std::abs(center.red() - 127) <= 1 && std::abs(center.blue() - 128) <= 1 && center.green() == 0, "alpha composite incorrect");
    require(image.pixelColor(10, 10) == QColor(Qt::black) && image.pixelColor(26, 26) == QColor(Qt::red), "ellipse bounds or rectangle wrong");
    require(render(25).pixelColor(50, 50) == QColor(Qt::black), "end frame included");
    sequence.graphicTracks.move(0, 1); require(render(0).pixelColor(50, 50) == QColor(Qt::red), "layer ordering incorrect");
    sequence.graphicTracks.last().visible = false; require(render(0).pixelColor(50, 50).red() == 0, "hidden layer still rendered");
    sequence.graphicTracks = f.sequence().graphicTracks;
    auto& title = sequence.graphicTracks[0].clips[0]; title.kind = "text"; title.text = "SceneForge <plain>";
    title.fontFamily = QFontDatabase::systemFont(QFontDatabase::GeneralFont).family(); title.color = "#FFFFFFFF"; title.fontSize = .15;
    require(media::validateSequenceGraphicFonts(sequence, &error), error); image = render(17);
    bool found = false;
    for (int y = 0; y < image.height(); ++y) for (int x = 0; x < image.width(); ++x) found |= image.pixelColor(x, y).red() > 0;
    require(found, "title produced no pixels"); title.fontFamily = "SceneForge-Nonexistent-Font-" + id();
    require(!media::validateSequenceGraphicFonts(sequence, &error) && error.contains(title.fontFamily), "missing font silently substituted");
    sequence.graphicTracks[0].visible = false; require(media::validateSequenceGraphicFonts(sequence, &error), "hidden missing font blocked playback");
    std::cout << "PASS actual rectangle/ellipse/title pixels, alpha, layer order, boundaries and missing-font rejection\n";
}
void animatedGraphics()
{
    Fixture f; f.add(); auto sequence = f.sequence(); auto& clip = sequence.graphicTracks[0].clips[0];
    clip.start = {0,1}; clip.end = {2,1}; clip.x = .1; clip.y = .2; clip.width = .2; clip.height = .2;
    clip.animation = defaultGraphicAnimation();
    clip.animation->parameters["offsetX"].keys = {{{0,1},0,"linear"},{{1,1},.5,"linear"}};
    clip.animation->parameters["opacity"].keys = {{{0,1},1,"linear"},{{1,1},.5,"linear"}};
    QString error; QByteArray encoded; require(encodeEditSequence(sequence,&encoded,&error),error);
    require(QString::fromUtf8(encoded).contains("\"formatVersion\":25"),"animated graphics did not select format 25");
    EditSequenceDraft decoded; require(decodeEditSequence(encoded,&decoded,&error),error);
    require(decoded.graphicTracks[0].clips[0].animation == clip.animation,"animation codec changed curves");
    const auto sliced = sliceSequenceClip(clip,{25,40},sequence.frameRate);
    require(sliced.animation && sliced.animation->offset == media::FrameBoundary{1,1},"graphic trim lost content phase");
    auto shifted = clip; positionSequenceClip(&shifted,50,sequence.frameRate);
    require(shifted.animation == clip.animation && media::frameAtBoundary(shifted.start,sequence.frameRate) == 50,"graphic move restarted animation");
    const auto render = [&](qint64 frame) {
        QImage black(100,100,QImage::Format_RGBA64); black.fill(Qt::black);
        media::SequenceVideoFrame target{frame,100,100,QByteArray(reinterpret_cast<const char*>(black.constBits()),black.sizeInBytes())};
        require(media::compositeSequenceGraphics(sequence,&target,&error),error);
        return QImage(reinterpret_cast<const uchar*>(target.rgba64.constData()),100,100,800,QImage::Format_RGBA64).copy();
    };
    const auto first = render(0), middle = render(25);
    require(first.pixelColor(15,25).rgba64().red() == 65535 && middle.pixelColor(65,25).rgba64().red() == 32768,"animated translation/opacity did not reach actual pixels");
    require(middle.pixelColor(15,25).red() < first.pixelColor(15,25).red(),"animated opacity did not affect pixels");
    require(render(10).pixelColor(35,25).rgba64().red() == 52428,"intermediate frame differs from independent position/alpha");
    SequenceCutPlan split, merged;
    require(planSequenceCut(sequence,{"split",clip.id,{},17},&split,&error),error);
    require(planSequenceCut(split.sequence,{"merge",clip.id,split.sequence.graphicTracks[0].clips[1].id,0},&merged,&error),error);
    require(merged.sequence.graphicTracks == sequence.graphicTracks,"animated split/merge lost exact phase");
    auto badJoin = split.sequence; badJoin.graphicTracks[0].clips[1].animation->offset = {};
    require(!planSequenceCut(badJoin,{"merge",clip.id,badJoin.graphicTracks[0].clips[1].id,0},&merged,&error),"discontinuous animation silently merged");
    const auto slipped = slipSequenceClip(sliced,3,sequence.frameRate);
    require(slipped.start == sliced.start && slipped.end == sliced.end && slipped.animation->offset == media::FrameBoundary{28,25},"slip changed position or lost animation");
    auto restored = trimSequenceClip(sliced,{0,50},sequence.frameRate);
    require(restored == clip,"restore trimmed animation changed data");
    const auto originalAnimation = clip.animation; clip.animation->enabled = false;
    const auto disabled = render(25); clip.animation.reset(); require(render(25) == disabled,"disabled animation changed base graphic");
    clip.animation = originalAnimation;
    auto fakeOld = QJsonDocument::fromJson(encoded).object(); fakeOld["formatVersion"] = 24;
    const auto before = decoded;
    require(!decodeEditSequence(QJsonDocument(fakeOld).toJson(),&decoded,&error) && decoded == before,"future graphic animation accepted as format24");
    clip.animation->parameters["rotation"].value = 90; clip.animation->parameters["scaleX"].value = 0;
    require(render(0).pixelColor(15,25) == QColor(Qt::black),"zero scale still visible");
    clip.animation = originalAnimation;
    QImage black(100,100,QImage::Format_RGBA64); black.fill(Qt::black);
    media::SequenceVideoFrame target{0,100,100,QByteArray(reinterpret_cast<const char*>(black.constBits()),black.sizeInBytes())};
    const auto pixels = target.rgba64; auto invalid = clip; invalid.id = id(); invalid.animation->parameters["opacity"].value = 2;
    sequence.graphicTracks.append({id(),"无效图层",true,{invalid}});
    require(!media::compositeSequenceGraphics(sequence,&target,&error) && target.rgba64 == pixels,"partial graphic failure changed caller pixels");
    std::cout << "PASS animated graphics codec, exact trim/move phase and transformed pixels\n";
}
void animationTransactions()
{
    Fixture f; f.add(); auto& c = f.c; const auto clipId = f.sequence().graphicTracks[0].clips[0].id;
    auto report = c.editGraphicAnimation(f.snapshot(),clipId); require(report["ready"].toBool(),report["error"].toString());
    QVariantMap request{{"clipId",clipId},{"animation",report["animation"]}};
    const QVariantMap edit{{"operation","setKey"},{"parameter","offsetX"},{"frame","25"},{"index","-1"},{"value",.25},{"interpolation","smooth"}};
    const auto changed = c.changeGraphicAnimation(f.snapshot(),request,edit); require(changed["ready"].toBool(),changed["error"].toString());
    request["animation"] = changed["animation"];
    const auto baseline = f.snapshot(), history = c.editSequenceHistory(baseline); const auto original = f.sequence();
    const auto review = c.previewGraphicAnimation(baseline,request); require(review["ready"].toBool() && f.sequence() == original,review["error"].toString());
    for (const auto* table : {"edit_sequence_versions","edit_sequence_history"}) {
        database(f.dbPath,[&](auto& db) { sql(db,QString("CREATE TRIGGER animation_failure BEFORE INSERT ON %1 BEGIN SELECT RAISE(ABORT,'test'); END").arg(table)); });
        require(!c.applyGraphicAnimation(baseline,request,review["confirmation"].toString()) && f.sequence() == original
            && c.editSequenceHistory(baseline) == history,"animation transaction failure consumed content/history");
        database(f.dbPath,[](auto& db) { sql(db,"DROP TRIGGER animation_failure"); });
    }
    auto altered = request; auto disabled = altered["animation"].toMap(); disabled["enabled"] = false; altered["animation"] = disabled;
    require(!c.applyGraphicAnimation(baseline,altered,review["confirmation"].toString()),"changed animation reused confirmation");
    auto ok = c.applyGraphicAnimation(baseline,request,review["confirmation"].toString()); require(ok,c.errorMessage()); const auto saved = f.sequence();
    require(saved.graphicTracks[0].clips[0].animation->parameters["offsetX"].keys[0].time == media::FrameBoundary{8,25},"timeline key lost exact local time");
    require(c.undoEditSequence(f.snapshot()) && f.sequence().graphicTracks == original.graphicTracks && c.redoEditSequence(f.snapshot())
        && f.sequence().graphicTracks == saved.graphicTracks,"animation undo/redo failed");
    // 撤销／重做产生新的修订身份；重开须恢复重做后的完整版本。
    const auto beforeReopen = f.sequence();
    require(c.closeProject() && c.openProject(f.path) && f.sequence() == beforeReopen
        && !c.applyGraphicAnimation(baseline,request,review["confirmation"].toString()),"animation reopen or stale window failed");
    auto invalid = request; auto bad = request["animation"].toMap(); bad["enabled"] = "false"; invalid["animation"] = bad;
    require(!c.previewGraphicAnimation(f.snapshot(),invalid)["ready"].toBool(),"invalid animation bool accepted");
    const auto copy = c.copyEditSequence(f.snapshot(),"动画副本"); require(!copy.isEmpty(),c.errorMessage());
    const auto copyBaseline = c.editSequenceSnapshot(copy); const auto copyReview = c.previewGraphicAnimation(copyBaseline,altered);
    require(copyReview["ready"].toBool() && c.applyGraphicAnimation(copyBaseline,altered,copyReview["confirmation"].toString())
        && f.sequence().graphicTracks == saved.graphicTracks,"independent animation copy changed original");
    auto trimValues = values(); trimValues["start"] = "20";
    require(c.saveEditSequenceGraphic(f.snapshot(),f.track,clipId,trimValues),c.errorMessage());
    require(f.sequence().graphicTracks[0].clips[0].animation->offset == media::FrameBoundary{3,25},"graphic editor trim restarted animation");
    require(c.undoEditSequence(f.snapshot()),"undo graphic trim failed");
    require(c.setEditSequenceLocked(f.snapshot(),clipId,true),c.errorMessage());
    require(!c.previewGraphicAnimation(f.snapshot(),altered)["ready"].toBool(),"locked animation edited");
    require(c.setEditSequenceLocked(f.snapshot(),clipId,false),c.errorMessage());
    ProjectInfo info; ProjectDraft draft; QString error;
    require(c.captureEditSequence(f.snapshot(),&info,&draft,&error),error); const auto packed = f.sequence(); require(c.closeProject(),c.errorMessage());
    ProjectInfo restored; const auto package = f.root.filePath("animation.sfpackage");
    require(ProjectPackageService::createPackage(info,package,{},&error) && ProjectPackageService::restorePackage(package,f.root.path(),&restored,&error),error);
    require(c.openProject(restored.path) && f.sequence() == packed,"animation package lost curves/history");
    std::cout << "PASS animation confirmation, rollback, time editing, lock, undo/redo, reopen, independent copy and package\n";
}
void animationMigration()
{
    Fixture f; f.add(); require(f.c.closeProject(),f.c.errorMessage()); QString old, history;
    database(f.dbPath,[&](auto& db) { old = scalar(db,"SELECT data_json FROM edit_sequence_versions"); history = scalar(db,"SELECT data_json FROM edit_sequence_history"); sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db,"PRAGMA user_version=60"); });
    require(f.c.openProject(f.path),f.c.errorMessage());
    database(f.dbPath,[&](auto& db) { require(scalar(db,"PRAGMA user_version") == "64" && scalar(db,"SELECT data_json FROM edit_sequence_versions") == old
        && scalar(db,"SELECT data_json FROM edit_sequence_history") == history,"schema61 rewrote old JSON"); });
    const auto backups = QDir(f.path+"/backups/migrations").entryList({"before-schema-61-*.sqlite"},QDir::Files);
    require(backups.size() == 1,"schema60 backup missing");
    database(f.path+"/backups/migrations/"+backups[0],[&](auto& db) { require(scalar(db,"PRAGMA user_version") == "60" && scalar(db,"SELECT data_json FROM edit_sequence_versions") == old,"backup was not original schema60"); });
    for (int location = 0; location < 3; ++location) {
        Fixture future; future.add(); const auto clipId = future.sequence().graphicTracks[0].clips[0].id;
        const QVariantMap request{{"clipId",clipId},{"animation",graphicAnimationJson(defaultGraphicAnimation()).toVariantMap()}};
        const auto review = future.c.previewGraphicAnimation(future.snapshot(),request);
        require(review["ready"].toBool() && future.c.applyGraphicAnimation(future.snapshot(),request,review["confirmation"].toString()),"future animation fixture");
        const auto snapshot = QJsonObject::fromVariantMap(future.snapshot()["sequence"].toMap());
        if (location) require(future.c.undoEditSequence(future.snapshot()),"undo future fixture");
        require(future.c.closeProject(),future.c.errorMessage());
        database(future.dbPath,[&](auto& db) {
            if (location == 2) {
                auto previous = QJsonDocument::fromJson(scalar(db,"SELECT data_json FROM edit_sequence_history").toUtf8()).object(); QJsonArray entries;
                for (const auto& entry : previous["entries"].toArray()) if (entry.toObject()["sequence"].toObject()["formatVersion"].toInt() < 25) entries.append(entry);
                previous["entries"] = entries; previous["redoIds"] = QJsonArray{};
                QSqlQuery q(db); q.prepare("UPDATE edit_sequence_history SET data_json=?"); q.addBindValue(QString::fromUtf8(QJsonDocument(previous).toJson(QJsonDocument::Compact))); require(q.exec(),q.lastError().text());
                auto project = QJsonDocument::fromJson(scalar(db,"SELECT snapshot_json FROM content_history WHERE scope_type='project' LIMIT 1").toUtf8()).object();
                project["editSequences"] = QJsonArray{snapshot}; q.prepare("UPDATE content_history SET snapshot_json=? WHERE scope_type='project'"); q.addBindValue(QString::fromUtf8(QJsonDocument(project).toJson(QJsonDocument::Compact))); require(q.exec(),q.lastError().text());
            } else sql(db,"DELETE FROM content_history WHERE scope_type='project'");
            sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db,"PRAGMA user_version=60");
        });
        const auto before = bytes(future.dbPath), files = QDir(future.path+"/backups/migrations").entryList(QDir::Files).join('\n').toUtf8();
        require(!future.c.openProject(future.path) && bytes(future.dbPath) == before
            && QDir(future.path+"/backups/migrations").entryList(QDir::Files).join('\n').toUtf8() == files,"premature animation migrated current/undo/project history");
    }
    std::cout << "PASS schema60 backup, schema61 upgrade, legacy byte preservation and premature animation rejection\n";
}
}
int main(int argc, char** argv)
{
    QGuiApplication app(argc, argv); QTemporaryDir config;
    QCoreApplication::setOrganizationName("SceneForgeGraphicsTests"); QCoreApplication::setApplicationName("Graphics");
    QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, config.path());
    try { codecAndBoundaries(); editsAndPersistence(); migration(); actualPixels(); animatedGraphics(); animationTransactions(); animationMigration(); }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
    return 0;
}
