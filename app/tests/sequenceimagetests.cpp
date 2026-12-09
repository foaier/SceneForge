#include "../src/project/projectcontroller.h"
#include "../src/project/projectpackageservice.h"
#include "../src/project/editsequencecodec.h"
#include "../src/project/editsequenceformat.h"
#include "../src/project/sequencegroups.h"
#include "../src/project/sequenceimageinputs.h"
#include "../src/media/sequenceassetsnapshot.h"
#include "../src/media/sequenceformatsources.h"
#include "../src/media/sequencepicturesnapshot.h"
#include "../src/media/sequenceimagerender.h"
#include <QColorSpace>
#include <QImage>
#include <QColor>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSettings>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QUuid>
#include <functional>
#include <cmath>
#include <iostream>
#include <source_location>
#include <stdexcept>

using namespace sceneforge;
using namespace sceneforge::project;
namespace {
void require(bool ok, const QString& message, std::source_location at = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(at.line()) + ": " + message).toStdString()); }
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
QByteArray bytes(const QString& path) { QFile f(path); require(f.open(QIODevice::ReadOnly), f.errorString()); return f.readAll(); }
void write(const QString& path, const QByteArray& data) { QFile f(path); require(f.open(QIODevice::WriteOnly) && f.write(data) == data.size(), f.errorString()); }
void database(const QString& path, const std::function<void(QSqlDatabase&)>& action) {
    const auto name = id();
    { auto db = QSqlDatabase::addDatabase("QSQLITE", name); db.setDatabaseName(path); require(db.open(), db.lastError().text()); action(db); db.close(); }
    QSqlDatabase::removeDatabase(name);
}
QString scalar(QSqlDatabase& db, const QString& sql) { QSqlQuery q(db); require(q.exec(sql) && q.next(), q.lastError().text()); return q.value(0).toString(); }
void execute(QSqlDatabase& db, const QString& sql) { QSqlQuery q(db); require(q.exec(sql), q.lastError().text()); }
struct Fixture {
    QTemporaryDir root; ProjectController c; QString ref, assetId, version, track, projectPath, dbPath; QVariantMap asset;
    explicit Fixture(bool jpeg = false) {
        require(c.setLibraryRoot(root.path()) && c.createProject("静态图片", {}, "series") && c.createScene(), c.errorMessage());
        const auto scene = c.scenes()[0].toMap()["id"].toString(); require(c.createVisualReference(scene), c.errorMessage());
        ref = c.visualReferences()[0].toMap()["id"].toString();
        QImage image(64, 32, jpeg ? QImage::Format_RGB32 : QImage::Format_RGBA64);
        image.fill(jpeg ? QColor(20, 180, 240) : QColor(20, 180, 240, 128)); image.setColorSpace(QColorSpace::SRgb);
        const auto source = root.filePath(jpeg ? "source.jpg" : "source.png"); require(image.save(source, jpeg ? "JPEG" : "PNG", 100), "image fixture");
        require(c.importVisualImage(c.visualReferenceSnapshot(ref), QUrl::fromLocalFile(source), {}), c.errorMessage());
        asset = c.visualReferenceSnapshot(ref)["reference"].toMap()["assets"].toList()[0].toMap(); assetId = asset["id"].toString();
        require(c.updateVisualImage(c.visualReferenceSnapshot(ref), assetId, {{"status", "accepted"}, {"rightsStatus", "owned"}}), c.errorMessage());
        version = c.createEditSequence(c.editSequenceSnapshot(), "图片剪辑", "中文", 25, 1, 320, 180); require(!version.isEmpty(), c.errorMessage());
        require(c.addEditSequenceTrack(snapshot(), "graphic", "图片轨"), c.errorMessage()); track = sequence().graphicTracks[0].id;
        projectPath = c.currentProjectPath(); dbPath = QDir(projectPath).filePath("project.sqlite");
    }
    QVariantMap snapshot() { return c.editSequenceSnapshot(version); }
    EditSequenceDraft sequence() {
        EditSequenceDraft s; QString error; require(decodeEditSequence(QJsonDocument(QJsonObject::fromVariantMap(snapshot()["sequence"].toMap())).toJson(), &s, &error), error); return s;
    }
    QVariantMap values() { return {{"name", "原图"}, {"kind", "image"}, {"mode", "frames"}, {"start", "2"}, {"end", "6"},
        {"x", 0.0}, {"y", 0.0}, {"width", 1.0}, {"height", 1.0}, {"color", "#FFFFFFFF"}, {"text", ""}, {"fontFamily", ""},
        {"fontSize", .08}, {"bold", false}, {"alignment", "center"},
        {"image", QVariantMap{{"referenceId", ref}, {"assetId", assetId}, {"sha256", asset["sha256"]}, {"allowUntaggedSRgb", false}, {"opacity", 1.0}}}}; }
    void add() { require(c.saveEditSequenceGraphic(snapshot(), track, {}, values()), c.errorMessage()); }
    void capture(ProjectInfo* info, ProjectDraft* draft) { QString error; require(c.captureEditSequence(snapshot(), info, draft, &error), error); }
};
void codecAndTransactions()
{
    Fixture f; f.add(); auto& c = f.c; const auto original = f.sequence(); const auto clipId = original.graphicTracks[0].clips[0].id;
    QString error; QByteArray encoded; require(encodeEditSequence(original, &encoded, &error), error);
    auto json = QJsonDocument::fromJson(encoded).object(); require(json["formatVersion"] == 10, "image requires format 10");
    EditSequenceDraft decoded; require(decodeEditSequence(encoded, &decoded, &error) && decoded == original, "image roundtrip");
    for (const auto format : {8, 9, 11}) { auto bad = json; bad["formatVersion"] = format; decoded = original;
        require(!decodeEditSequence(QJsonDocument(bad).toJson(), &decoded, &error) && decoded == original, "wrong format accepted or output changed"); }
    auto bad = original; bad.graphicTracks[0].clips[0].image.reset(); require(!validateEditSequence(bad, &error), "image without source accepted");
    bad = original; bad.graphicTracks[0].clips[0].kind = "rectangle"; require(!validateEditSequence(bad, &error), "shape carried image payload");
    bad = original; bad.graphicTracks[0].clips[0].image->opacity = 1.01; require(!validateEditSequence(bad, &error), "invalid opacity accepted");
    const auto tracks = json["graphicTracks"].toArray(); const auto track = tracks[0].toObject(); const auto clips = track["clips"].toArray();
    const auto imageFields = clips[0].toObject()["image"].toObject();
    for (const auto& field : imageFields.keys()) {
        auto incomplete = imageFields; incomplete.remove(field); auto clip = clips[0].toObject(); clip["image"] = incomplete;
        auto cs = clips; cs[0] = clip; auto t = track; t["clips"] = cs; auto ts = tracks; ts[0] = t; auto object = json; object["graphicTracks"] = ts;
        decoded = original;
        require(!decodeEditSequence(QJsonDocument(object).toJson(), &decoded, &error) && decoded == original, "missing image JSON field accepted");
    }
    const auto history = c.editSequenceHistory(f.snapshot()); auto values = f.values(); auto image = values["image"].toMap(); image["allowUntaggedSRgb"] = "false"; values["image"] = image;
    require(!c.saveEditSequenceGraphic(f.snapshot(), f.track, clipId, values) && f.sequence() == original, "wrong image bool accepted");
    values = f.values(); image = values["image"].toMap(); image["assetId"] = id(); values["image"] = image;
    require(!c.saveEditSequenceGraphic(f.snapshot(), f.track, clipId, values) && f.sequence() == original, "missing image rebound silently");
    for (const auto table : {"edit_sequence_versions", "edit_sequence_history"}) {
        database(f.dbPath, [&](auto& db) { execute(db, QString("CREATE TRIGGER image_failure BEFORE INSERT ON %1 BEGIN SELECT RAISE(ABORT,'test'); END").arg(table)); });
        values = f.values(); values["name"] = "保存失败";
        require(!c.saveEditSequenceGraphic(f.snapshot(), f.track, clipId, values) && f.sequence() == original && c.editSequenceHistory(f.snapshot()) == history, "failed image edit consumed history");
        database(f.dbPath, [](auto& db) { execute(db, "DROP TRIGGER image_failure"); });
    }
    const auto stale = f.snapshot(); values = f.values(); image = values["image"].toMap(); image["opacity"] = .5; values["image"] = image;
    require(c.saveEditSequenceGraphic(f.snapshot(), f.track, clipId, values), c.errorMessage());
    require(!c.saveEditSequenceGraphic(stale, f.track, clipId, f.values()), "stale image save accepted");
    require(c.undoEditSequence(f.snapshot()) && f.sequence().graphicTracks == original.graphicTracks, "image undo lost source");
    require(c.redoEditSequence(f.snapshot()) && f.sequence().graphicTracks[0].clips[0].image->opacity == .5, "image redo lost opacity");
    std::cout << "PASS strict image codec, explicit sources, atomic edits, stale windows and history\n";
}
void sourceSnapshotsAndReuse()
{
    Fixture f; f.add(); ProjectInfo info; ProjectDraft draft; f.capture(&info, &draft); QString error; std::atomic_bool cancelled{false};
    media::SequenceAssetSnapshot snapshot; require(snapshot.prepare(info, draft, f.version, cancelled, &error), error);
    require(snapshot.plan().images.size() == 1 && snapshot.plan().assets.isEmpty() && !snapshot.imagePath(f.assetId).isEmpty(), "image masqueraded as video");
    auto changed = draft; auto& asset = changed.episodes[0].visualReferences[0].assets[0]; auto metadata = asset.toMap(); metadata["status"] = "rejected"; asset = metadata;
    SequenceInputPlan plan; require(collectSequenceInputs(changed, f.version, &plan, &error) && plan.images.size() == 1 && !snapshot.matchesContext(info, changed), "adoption change invisible");
    require(plan.sequence == draft.editSequences[0] && !plan.issues.isEmpty(), "candidate change replaced clip");
    changed.episodes[0].visualReferences[0].assets.clear(); const auto prior = plan.contextDigest;
    require(!collectSequenceInputs(changed, f.version, &plan, &error) && plan.contextDigest == prior, "missing source published plan");
    changed = draft;
    auto otherRef = changed.episodes[0].visualReferences[0]; otherRef.id = id(); changed.episodes[0].visualReferences.append(otherRef);
    auto otherClip = changed.editSequences[0].graphicTracks[0].clips[0]; otherClip.id = id(); otherClip.image->referenceId = otherRef.id;
    changed.editSequences[0].graphicTracks.append({id(), "共享原图", true, {otherClip}});
    require(collectSequenceInputs(changed, f.version, &plan, &error) && plan.images.size() == 1, "shared immutable image duplicated in source plan");
    auto conflicting = otherRef.assets[0].toMap(); conflicting["sha256"] = QString(64, '0');
    changed.episodes[0].visualReferences[1].assets[0] = conflicting;
    changed.editSequences[0].graphicTracks[1].clips[0].image->sha256 = QString(64, '0');
    require(!collectSequenceInputs(changed, f.version, &plan, &error), "same image ID with conflicting registrations accepted");
    const auto sourcePath = QDir(info.path).filePath(f.asset["path"].toString()); const auto originalBytes = bytes(sourcePath); auto tampered = originalBytes; tampered[tampered.size() / 2] ^= 1; write(sourcePath, tampered);
    require(!snapshot.verifyOriginals(cancelled, &error), "same-length image replacement accepted"); write(sourcePath, originalBytes);
    require(snapshot.verifyOriginals(cancelled, &error), error);
    media::SequenceAssetSnapshot limited; media::SequenceSnapshotLimits limits; limits.maximumTotalBytes = originalBytes.size() - 1;
    require(!limited.prepare(info, draft, f.version, cancelled, &error, limits) && !limited.isPrepared(), "image budget ignored");
    auto source = f.sequence(); const auto clipId = source.graphicTracks[0].clips[0].id;
    const auto report = f.c.editSequenceOrigins(f.snapshot(), clipId); bool visual = false, scene = false;
    for (const auto& item : report["entries"].toList()) { const auto entry = item.toMap();
        if (entry["kind"] == "visual") visual = entry["id"] == f.ref && entry["parentId"] == f.assetId && entry["available"].toBool();
        if (entry["kind"] == "scene") scene = entry["available"].toBool(); }
    require(visual && scene, "image origins lack exact image or scene");
    require(f.c.saveEditSequenceGroup(f.snapshot(), {}, {{"name", "图片单元"}, {"kind", "overlay"}, {"sourceId", ""}, {"memberIds", QVariantList{clipId}}}, true), f.c.errorMessage());
    source = f.sequence(); auto target = source; target.graphicTracks.clear(); target.groups.clear(); target.episodeId = id(); target.language = "English"; target.frameRate = {30000, 1001};
    EditSequenceDraft reused; QStringList notices;
    require(reuseSequenceGroup(source, source.groups[0].id, target, 60, &reused, &notices, &error), error);
    require(reused.graphicTracks[0].clips[0].image == source.graphicTracks[0].clips[0].image
        && media::frameAtBoundary(reused.graphicTracks[0].clips[0].start, target.frameRate) == 60 && reused.graphicTracks[0].clips[0].id != clipId, "cross-episode reuse lost exact image or timing");
    const auto copy = f.c.copyEditSequence(f.snapshot(), "独立图片版本"); require(!copy.isEmpty(), f.c.errorMessage());
    require(f.c.duplicateEpisode(source.episodeId), f.c.errorMessage());
    const auto versions = f.c.editSequences(); require(!versions.isEmpty(), "episode copy lost versions");
    auto copiedJson = f.c.editSequenceSnapshot(versions[0].toMap()["versionId"].toString())["sequence"].toMap(); EditSequenceDraft copied;
    require(decodeEditSequence(QJsonDocument(QJsonObject::fromVariantMap(copiedJson)).toJson(), &copied, &error), error);
    const auto& copyImage = *copied.graphicTracks[0].clips[0].image;
    require(copyImage.referenceId != f.ref && copyImage.assetId == f.assetId && copyImage.sha256 == f.asset["sha256"], "episode copy changed original or retained old reference");
    std::cout << "PASS source changes, private snapshots/budgets, exact origin and cross-version/episode reuse\n";
}
void packageAndMigration()
{
    Fixture f; f.add(); const auto original = f.sequence(); ProjectInfo info; ProjectDraft draft; f.capture(&info, &draft); QString error;
    require(f.c.closeProject(), f.c.errorMessage());
    const auto package = f.root.filePath("images.sfpackage"); ProjectInfo restored;
    require(ProjectPackageService::createPackage(info, package, ProjectPackageContents{}, &error) && ProjectPackageService::restorePackage(package, f.root.path(), &restored, &error)
        && f.c.openProject(restored.path) && f.sequence() == original, error + f.c.errorMessage());
    ProjectInfo restoredInfo; ProjectDraft restoredDraft; f.capture(&restoredInfo, &restoredDraft); media::SequenceAssetSnapshot snapshot; std::atomic_bool cancelled{false};
    require(snapshot.prepare(restoredInfo, restoredDraft, f.version, cancelled, &error), error);
    require(f.c.undoEditSequence(f.snapshot()) && f.c.closeProject(), f.c.errorMessage());
    QString content, history;
    database(restored.path + "/project.sqlite", [&](auto& db) { content = scalar(db, "SELECT data_json FROM edit_sequence_versions"); history = scalar(db, "SELECT data_json FROM edit_sequence_history"); execute(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); execute(db, "PRAGMA user_version=45"); });
    const auto oldBytes = bytes(restored.path + "/project.sqlite");
    require(!f.c.openProject(restored.path) && bytes(restored.path + "/project.sqlite") == oldBytes, "future image in history allowed into v45");
    database(restored.path + "/project.sqlite", [](auto& db) { execute(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); execute(db, "PRAGMA user_version=46"); });
    require(f.c.openProject(f.projectPath) && f.c.closeProject(), f.c.errorMessage());
    database(f.dbPath, [](auto& db) { execute(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); execute(db, "PRAGMA user_version=45"); }); const auto before = bytes(f.dbPath);
    require(!f.c.openProject(f.projectPath) && bytes(f.dbPath) == before, "future image in current snapshot accepted in v45");
    database(f.dbPath, [](auto& db) { execute(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); execute(db, "PRAGMA user_version=46"); });
    Fixture legacy; require(legacy.c.closeProject(), legacy.c.errorMessage());
    database(legacy.dbPath, [&](auto& db) { content = scalar(db, "SELECT data_json FROM edit_sequence_versions"); history = scalar(db, "SELECT data_json FROM edit_sequence_history"); execute(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); execute(db, "PRAGMA user_version=45"); });
    require(legacy.c.openProject(legacy.projectPath) && legacy.c.closeProject(), legacy.c.errorMessage());
    database(legacy.dbPath, [&](auto& db) { require(scalar(db, "PRAGMA user_version") == "64" && scalar(db, "SELECT data_json FROM edit_sequence_versions") == content
        && scalar(db, "SELECT data_json FROM edit_sequence_history") == history, "migration rewrote legacy bytes"); });
    require(QDir(legacy.projectPath + "/backups/migrations").entryList({"before-schema-46-*.sqlite"}, QDir::Files).size() == 1, "migration backup missing");
    // 图片也可能只存在于作品级快照中，不能绕过旧库格式检查。
    QByteArray imageJson; require(encodeEditSequence(original, &imageJson, &error), error);
    database(legacy.dbPath, [&](auto& db) {
        QSqlQuery q(db); require(q.prepare("UPDATE content_history SET snapshot_json=json_set(snapshot_json,'$.editSequences',json(?)) WHERE scope_type='project'"), q.lastError().text());
        q.addBindValue(QString::fromUtf8(QJsonDocument(QJsonArray{QJsonDocument::fromJson(imageJson).object()}).toJson(QJsonDocument::Compact)));
        require(q.exec() && q.numRowsAffected() > 0, "project history fixture missing"); execute(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); execute(db, "PRAGMA user_version=45");
    });
    const auto projectHistoryBytes = bytes(legacy.dbPath);
    require(!legacy.c.openProject(legacy.projectPath) && bytes(legacy.dbPath) == projectHistoryBytes, "future image only in project history accepted in v45");
    ProjectPackageContents contents; contents.visualReferences = false; const auto filtered = f.root.filePath("no-images.sfpackage");
    require(ProjectPackageService::createPackage(info, filtered, contents, &error) && ProjectPackageService::restorePackage(filtered, f.root.path(), &restored, &error), error);
    database(restored.path + "/project.sqlite", [](auto& db) { require(scalar(db, "SELECT count(*) FROM edit_sequence_versions") == "0"
        && scalar(db, "SELECT count(*) FROM edit_sequence_history") == "0", "excluded image references survived through edit history"); });
    std::cout << "PASS image packages/exclusion, legacy migration backup and current/historical future-format refusal\n";
}
void actualWorker(const QString& probeWorker, const QString& pictureWorker)
{
    for (const bool jpeg : {false, true}) {
        Fixture f(jpeg); f.add(); ProjectInfo info; ProjectDraft draft; f.capture(&info, &draft); QString error; std::atomic_bool cancelled{false};
        auto& sequence = draft.editSequences[0]; auto tail = sequence.graphicTracks[0].clips[0]; tail.id = id(); tail.kind = "rectangle"; tail.image.reset(); tail.start = {0, 1}; tail.end = {7, 25};
        sequence.graphicTracks.append({id(), "隐藏的时长边界", false, {tail}});
        sequence.graphicTracks[0].clips[0].image->allowUntaggedSRgb = jpeg;
        auto session = std::make_shared<media::SequenceMediaSession>();
        require(session->prepare(info, draft, f.version, probeWorker, cancelled, &error), error);
        media::SequenceRenderSnapshot render; require(media::makeSequenceRenderSnapshot(*session, &render, &error), error);
        auto animatedSnapshot = render; auto& animated = animatedSnapshot.sequence.graphicTracks[0].clips[0];
        animated.width = .1; animated.height = .1; animated.animation = defaultGraphicAnimation();
        animated.animation->parameters["scaleX"].keys = {{{0,1},1,"linear"},{{1,1},10,"linear"}};
        animated.animation->parameters["scaleY"].value = 10;
        media::SequenceImageRenderer animatedImages;
        require(animatedImages.prepare(animatedSnapshot,{320,180},std::make_shared<std::atomic_bool>(false),&error),error);
        require(animatedImages.image(*animated.image,&error).size() == QSize(64,32),"animation enlargement decoded only the base thumbnail");
        animated.animation->parameters["scaleY"].value = 1;
        media::SequenceImageRenderer horizontalImages;
        require(horizontalImages.prepare(animatedSnapshot,{320,180},std::make_shared<std::atomic_bool>(false),&error),error);
        require(horizontalImages.image(*animated.image,&error).size() == QSize(64,32),"horizontal animation enlargement limited by unchanged height");
        animated.animation->parameters["scaleX"].keys.clear();
        animated.animation->parameters["scaleY"].value = -10;
        media::SequenceImageRenderer verticalImages;
        require(verticalImages.prepare(animatedSnapshot,{320,180},std::make_shared<std::atomic_bool>(false),&error),error);
        require(verticalImages.image(*animated.image,&error).size() == QSize(64,32),"vertical flipped enlargement limited by unchanged width");
        QByteArray encoded; require(media::encodeSequenceRenderSnapshot(render, &encoded, &error) && QJsonDocument::fromJson(encoded)["formatVersion"] == 3, error);
        media::SequenceRenderSnapshot decoded; require(media::decodeSequenceRenderSnapshot(encoded, &decoded, &error) && decoded.images.size() == 1, error);
        auto malformed = render; malformed.images.append(render.images[0]); require(!media::validateSequenceRenderSnapshot(malformed, &error), "duplicate render image accepted");
        malformed = render; malformed.images[0].sha256 = QString(64, '0'); require(!media::validateSequenceRenderSnapshot(malformed, &error), "wrong render image digest accepted");
        malformed = render; malformed.images.clear(); require(!media::validateSequenceRenderSnapshot(malformed, &error), "missing render image accepted");
        media::SequencePictureRequest request; request.snapshot = render; request.endFrame = 7; request.displaySize = {320, 180};
        const auto key = media::sequencePictureCacheKey(request, QByteArray(32, 'r')); require(key.size() == 32, "image cache unavailable");
        auto secondSession = std::make_shared<media::SequenceMediaSession>(); require(secondSession->prepare(info, draft, f.version, probeWorker, cancelled, &error), error);
        require(media::makeSequenceRenderSnapshot(*secondSession, &request.snapshot, &error)
            && request.snapshot.images[0].path != render.images[0].path && media::sequencePictureCacheKey(request, QByteArray(32, 'r')) == key, "cache depends on temporary image path");
        request.snapshot.sequence.graphicTracks[0].clips[0].image->opacity = .5;
        require(media::sequencePictureCacheKey(request, QByteArray(32, 'r')) != key, "image opacity omitted from cache identity");
        media::SequencePictureSnapshot picture;
        require(picture.prepare(pictureWorker, session, 0, 7, cancelled, &error, 60000, media::maximumSequencePictureBytes, {320, 180}), error);
        for (qint64 frame : {0, 2, 5, 6}) {
            media::SequenceVideoFrame pixels; require(picture.readFrame(frame, cancelled, &pixels, &error), error);
            const QImage image(reinterpret_cast<const uchar*>(pixels.rgba64.constData()), pixels.width, pixels.height, pixels.width * 8, QImage::Format_RGBA64);
            const auto pixel = image.pixelColor(160, 90);
            if (frame == 0 || frame == 6) require(pixel == QColor(Qt::black), "image outside half-open interval");
            else { const auto factor = jpeg ? 1.0 : 128.0 / 255; require(std::abs(pixel.red() - 20 * factor) < 3 && std::abs(pixel.green() - 180 * factor) < 3
                && std::abs(pixel.blue() - 240 * factor) < 3 && pixel.alpha() == 255, "worker image color/alpha wrong");
                require(image.pixelColor(160, 3) == QColor(Qt::black), "aspect fit stretched image"); }
        }
        media::SequenceAssetSnapshot originals; require(originals.prepare(info, draft, f.version, cancelled, &error), error); QVariantList rows;
        require(media::describeSequenceImageSources(originals, {320, 180, 2, {25, 1}}, cancelled, &rows, &error)
            && rows.size() == 1 && rows[0].toMap()["facts"].toMap()["width"].toInt() == 64, error);
        require(picture.verifySources(cancelled, &error), error);
        auto& animatedClip = sequence.graphicTracks[0].clips[0]; animatedClip.animation = defaultGraphicAnimation();
        animatedClip.animation->parameters["opacity"].keys = {{{0,1},1,"linear"},{{4,25},0,"linear"}};
        auto animatedSession = std::make_shared<media::SequenceMediaSession>();
        require(animatedSession->prepare(info,draft,f.version,probeWorker,cancelled,&error),error);
        media::SequencePictureSnapshot animatedPicture;
        require(animatedPicture.prepare(pictureWorker,animatedSession,0,7,cancelled,&error,60000,media::maximumSequencePictureBytes,{320,180}),error);
        // 图片从第 2 帧开始，四帧淡出的中点在序列第 4 帧。
        media::SequenceVideoFrame middle; require(animatedPicture.readFrame(4,cancelled,&middle,&error),error);
        const QImage animatedImage(reinterpret_cast<const uchar*>(middle.rgba64.constData()),middle.width,middle.height,middle.width*8,QImage::Format_RGBA64);
        const auto pixel = animatedImage.pixelColor(160,90); const double factor = jpeg ? .5 : .5*128/255;
        require(std::abs(pixel.red()-20*factor)<3 && std::abs(pixel.green()-180*factor)<3 && std::abs(pixel.blue()-240*factor)<3,"isolated image animation middle alpha incorrect");
        require(animatedPicture.verifySources(cancelled,&error),error);
    }
    std::cout << "PASS isolated PNG/JPEG rendering, alpha/aspect/time boundaries, actual facts, strict protocol and cache identity\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir settings;
    QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    try { require(argc == 3, "expected probe and picture worker paths"); codecAndTransactions(); sourceSnapshotsAndReuse(); packageAndMigration(); actualWorker(QString::fromLocal8Bit(argv[1]), QString::fromLocal8Bit(argv[2])); return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
