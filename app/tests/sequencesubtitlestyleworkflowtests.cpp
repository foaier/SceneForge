#include "../src/project/projectcontroller.h"
#include "../src/project/editsequencecodec.h"
#include "../src/project/editsequencediff.h"
#include "../src/project/sequencesubtitles.h"
#include "../src/project/sequencesubtitlestylecodec.h"
#include "../src/project/sequenceinputs.h"
#include "../src/project/sequencegroups.h"
#include "../src/project/projectpackageservice.h"
#include "../src/media/sequencepicturesnapshot.h"
#include "../src/media/sequencepicturecache.h"
#include "../src/media/sequencesubtitlerender.h"
#include "../src/media/sequencepreviewplan.h"
#include <QDir>
#include <QFile>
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
#include <cmath>
#include <iostream>
#include <source_location>
#include <stdexcept>

using namespace sceneforge;
using namespace sceneforge::project;
namespace {
void require(bool ok,const QString& message,std::source_location at = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(at.line())+": "+message).toStdString()); }
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
void database(const QString& path,const std::function<void(QSqlDatabase&)>& action)
{
    const auto name = id();
    { auto db = QSqlDatabase::addDatabase("QSQLITE",name); db.setDatabaseName(path); require(db.open(),db.lastError().text()); action(db); db.close(); }
    QSqlDatabase::removeDatabase(name);
}
void sql(QSqlDatabase& db,const QString& statement) { QSqlQuery q(db); require(q.exec(statement),q.lastError().text()); }
QString scalar(QSqlDatabase& db,const QString& statement) { QSqlQuery q(db); require(q.exec(statement) && q.next(),q.lastError().text()); return q.value(0).toString(); }
QByteArray bytes(const QString& path) { QFile f(path); require(f.open(QIODevice::ReadOnly),f.errorString()); return f.readAll(); }
struct Fixture {
    QTemporaryDir root; ProjectController c; ProjectInfo info; QString version,path,dbPath,bindingId,trackId;
    Fixture() {
        ProjectRepository repository; ProjectDraft draft; QString error;
        require(repository.setLibraryRoot(root.path(),&error) && repository.createProject("字幕样式",{},"series",&info,&error)
            && repository.loadDraft(&draft,&error),error);
        SubtitleTrackDraft track; track.id = id(); trackId = track.id; track.revisionId = id(); track.episodeId = draft.episodes[0].id; track.language = "中文";
        SubtitleSegmentDraft cue; cue.id = id(); cue.revisionId = id(); cue.dialogueId = id(); cue.candidateId = id();
        cue.text = "字幕 <纯文本>"; cue.endMilliseconds = 2000; track.segments = {cue}; draft.subtitleTracks = {track};
        require(repository.saveDraft(draft,&error),error); repository.closeProject();
        path = info.path; dbPath = QDir(path).filePath("project.sqlite");
        require(c.setLibraryRoot(root.path()) && c.openProject(path),c.errorMessage());
        version = c.createEditSequence(c.editSequenceSnapshot(),"字幕独立版本","中文",25,1,320,180);
        require(!version.isEmpty() && c.bindEditSequenceSubtitles(snapshot(),{},trackId,0,2000,0),c.errorMessage());
        bindingId = sequence().subtitleBindings[0].id;
    }
    QVariantMap snapshot() const { return c.editSequenceSnapshot(version); }
    EditSequenceDraft sequence() const {
        EditSequenceDraft result; QString error;
        require(decodeEditSequence(QJsonDocument(QJsonObject::fromVariantMap(snapshot()["sequence"].toMap())).toJson(),&result,&error),error); return result;
    }
    ProjectDraft draft() const { ProjectInfo project; ProjectDraft result; QString error; require(c.captureEditSequence(snapshot(),&project,&result,&error),error); return result; }
    QVariantMap request() {
        auto style = defaultSequenceSubtitleStyle(0); style.x = .1; style.y = .2; style.width = .6; style.height = .5;
        style.color = "#00000000"; style.background = "#FFFF0000"; style.animation = defaultGraphicAnimation();
        style.animation->parameters["opacity"].keys = {{{0,1},1,"linear"},{{2,1},0,"linear"}};
        return {{"bindingId",bindingId},{"style",sequenceSubtitleStyleJson(style).toVariantMap()}};
    }
    void save(const QVariantMap& values) {
        const auto preview = c.previewSequenceSubtitleStyle(snapshot(),values); require(preview["canApply"].toBool(),preview["error"].toString());
        require(c.applySequenceSubtitleStyle(snapshot(),values,preview["confirmation"].toString()),c.errorMessage());
    }
};
void transactions()
{
    Fixture f; auto& c = f.c; const auto original = f.sequence(); const auto baseline = f.snapshot();
    auto values = f.request(); const auto review = c.previewSequenceSubtitleStyle(baseline,values), history = c.editSequenceHistory(baseline);
    require(review["ready"].toBool() && review["canApply"].toBool() && f.sequence() == original,review["error"].toString());
    for (const auto* table : {"edit_sequence_versions","edit_sequence_history"}) {
        database(f.dbPath,[&](auto& db){sql(db,QString("CREATE TRIGGER subtitle_style_failure BEFORE INSERT ON %1 BEGIN SELECT RAISE(ABORT,'test'); END").arg(table));});
        require(!c.applySequenceSubtitleStyle(baseline,values,review["confirmation"].toString()) && f.sequence() == original
            && c.editSequenceHistory(baseline) == history,"failed style save consumed history");
        database(f.dbPath,[](auto& db){sql(db,"DROP TRIGGER subtitle_style_failure");});
    }
    auto altered = values; auto style = altered["style"].toMap(); style["x"] = .3; altered["style"] = style;
    require(!c.applySequenceSubtitleStyle(baseline,altered,review["confirmation"].toString()),"changed style reused confirmation");
    f.save(values); const auto saved = f.sequence();
    require(sequenceTimelineDigest(saved) == sequenceTimelineDigest(original)
        && c.editSequenceSubtitleInfo(f.snapshot())["selection"].toMap()["staleBindings"] == 0,"style invalidated source mapping");
    QByteArray encoded; QString error; EditSequenceDraft decoded;
    require(encodeEditSequence(saved,&encoded,&error) && QJsonDocument::fromJson(encoded)["formatVersion"] == 26
        && decodeEditSequence(encoded,&decoded,&error) && decoded == saved,error);
    auto beforeStyle = original; auto untouched = original.subtitleBindings[0]; untouched.id = id(); beforeStyle.subtitleBindings.append(untouched);
    auto afterStyle = beforeStyle; afterStyle.subtitleBindings[0].style = saved.subtitleBindings[0].style;
    for (const auto& value : compareSequenceContents(beforeStyle,afterStyle))
        require(!value.toMap()["objectPath"].toString().contains(untouched.id),"format upgrade reported a change on untouched subtitles");
    auto old = QJsonDocument::fromJson(encoded).object(); old["formatVersion"] = 25;
    require(!decodeEditSequence(QJsonDocument(old).toJson(),&decoded,&error) && decoded == saved,"legacy format accepted subtitle style");
    require(c.undoEditSequence(f.snapshot()) && f.sequence().subtitleBindings == original.subtitleBindings && c.redoEditSequence(f.snapshot())
        && f.sequence().subtitleBindings == saved.subtitleBindings,"subtitle style undo/redo");
    const auto current = f.sequence(); require(c.closeProject() && c.openProject(f.path) && f.sequence() == current,"subtitle style reopen");
    require(!c.applySequenceSubtitleStyle(baseline,values,review["confirmation"].toString()),"old style window survived reopen");
    const auto copy = c.copyEditSequence(f.snapshot(),"独立样式"); require(!copy.isEmpty(),c.errorMessage());
    const auto copyBefore = c.editSequenceSnapshot(copy)["sequence"];
    require(c.bindEditSequenceSubtitles(f.snapshot(),f.bindingId,f.trackId,500,2000,24000)
        && f.sequence().subtitleBindings[0].style == saved.subtitleBindings[0].style,"reconfirm mapping lost style");
    const auto animationEdit = QVariantMap{{"operation","setKey"},{"parameter","offsetY"},{"frame","12"},{"index","-1"},{"value",.2},{"interpolation","smooth"}};
    const auto change = c.changeSequenceSubtitleAnimation(f.snapshot(),values,animationEdit);
    require(change["ready"].toBool(),change["error"].toString());
    require(readSequenceSubtitleStyle(QJsonValue::fromVariant(change["style"])).animation->parameters["offsetY"].keys[0].time == media::FrameBoundary{12,25},"relative subtitle time wrong");
    require(c.setEditSequenceLocked(f.snapshot(),f.bindingId,true),c.errorMessage());
    require(!c.previewSequenceSubtitleStyle(f.snapshot(),altered)["ready"].toBool(),"locked subtitles accepted style change");
    require(c.setEditSequenceLocked(f.snapshot(),f.bindingId,false),c.errorMessage());
    auto source = f.sequence(); const auto groupId = id();
    source.groups.append({groupId,id(),"字幕单元","custom",{},QStringList{f.bindingId}});
    auto target = source; target.subtitleBindings.clear(); target.groups.clear(); target.episodeId = id(); target.language = "English";
    target.frameRate = {24000,1001}; EditSequenceDraft reused; QStringList notices;
    require(reuseSequenceGroup(source,groupId,target,100,&reused,&notices,&error),error);
    require(reused.subtitleBindings[0].style == source.subtitleBindings[0].style
        && reused.subtitleBindings[0].origin->episodeId == source.episodeId,"cross-episode reuse lost style or exact animation");
    const auto packaged = f.sequence();
    require(c.closeProject(),c.errorMessage()); ProjectInfo restored;
    const auto package = f.root.filePath("subtitle-style.sfpackage");
    require(ProjectPackageService::createPackage(f.info,package,ProjectPackageContents{},&error)
        && ProjectPackageService::restorePackage(package,f.root.path(),&restored,&error)
        && c.openProject(restored.path) && f.sequence() == packaged,error+c.errorMessage());
    require(c.closeProject() && c.openProject(f.path),c.errorMessage());
    auto disabled = values["style"].toMap(); disabled["enabled"] = false; values["style"] = disabled; f.save(values);
    require(c.editSequenceSnapshot(copy)["sequence"] == copyBefore,"style leaked into independent version");
    values["style"] = QVariant{}; f.save(values); require(!f.sequence().subtitleBindings[0].style,"style removal");
    std::cout << "PASS style transactions, confirmations, mapping preservation, codec, copy, reopen, undo/redo and relative keys\n";
}
void migration()
{
    Fixture f; require(f.c.closeProject(),f.c.errorMessage()); QString old,history;
    database(f.dbPath,[&](auto& db){sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db,"PRAGMA user_version=61"); old=scalar(db,"SELECT data_json FROM edit_sequence_versions"); history=scalar(db,"SELECT data_json FROM edit_sequence_history");});
    require(f.c.openProject(f.path) && f.c.closeProject(),f.c.errorMessage());
    database(f.dbPath,[&](auto& db){require(scalar(db,"PRAGMA user_version") == "64" && scalar(db,"SELECT data_json FROM edit_sequence_versions") == old
        && scalar(db,"SELECT data_json FROM edit_sequence_history") == history,"subtitle migration rewrote legacy JSON");});
    const auto backups = QDir(f.path+"/backups/migrations").entryList({"before-schema-62-*.sqlite"},QDir::Files);
    require(backups.size() == 1,"subtitle style migration backup missing");
    database(f.path+"/backups/migrations/"+backups[0],[&](auto& db){require(scalar(db,"PRAGMA user_version") == "61" && scalar(db,"SELECT data_json FROM edit_sequence_versions") == old,"backup changed old schema/data");});
    require(f.c.openProject(f.path),f.c.errorMessage()); f.save(f.request()); require(f.c.closeProject(),f.c.errorMessage());
    database(f.dbPath,[](auto& db){sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db,"PRAGMA user_version=61");}); auto before = bytes(f.dbPath);
    require(!f.c.openProject(f.path) && bytes(f.dbPath) == before,"future current subtitle style accepted");
    database(f.dbPath,[](auto& db){sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db,"PRAGMA user_version=62");});
    require(f.c.openProject(f.path) && f.c.undoEditSequence(f.snapshot()) && f.c.closeProject(),f.c.errorMessage());
    database(f.dbPath,[](auto& db){sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db,"PRAGMA user_version=61");}); before = bytes(f.dbPath);
    require(!f.c.openProject(f.path) && bytes(f.dbPath) == before,"future historical subtitle style accepted");
    std::cout << "PASS schema61 backup, schema62 upgrade, original JSON and premature current/history rejection\n";
}
void defaultPlacement()
{
    Fixture f; auto& c = f.c; QString error;
    require(c.bindEditSequenceSubtitles(f.snapshot(),{},f.trackId,0,2000,0),c.errorMessage());
    const auto secondId = f.sequence().subtitleBindings[1].id;
    const auto compareDefault = [&](int order) {
        const auto report = c.editSequenceSubtitleStyle(f.snapshot(),f.bindingId);
        require(report["ready"].toBool(),report["error"].toString());
        SequenceInputPlan plan; require(collectSequenceInputs(f.draft(),f.version,&plan,&error),error);
        require(!plan.subtitles.isEmpty() && plan.subtitles[0].bindingId == f.bindingId,"missing primary subtitle overlay");
        const auto displayed = readSequenceSubtitleStyle(QJsonValue::fromVariant(report["style"]));
        require(displayed == plan.subtitles[0].style && displayed == defaultSequenceSubtitleStyle(order),
            "editor default does not match actual visible subtitle position");
    };
    compareDefault(1);
    require(c.changeEditSequenceSubtitlePresentation(f.snapshot(),secondId,false,0),c.errorMessage());
    compareDefault(0);
    require(c.changeEditSequenceSubtitlePresentation(f.snapshot(),secondId,true,0),c.errorMessage());
    auto draft = f.draft(); draft.editSequences[0].subtitleBindings[1].trackRevisionId = id();
    require(c.closeProject(),c.errorMessage()); ProjectRepository repository;
    require(repository.setLibraryRoot(f.root.path(),&error)
        && repository.openProject(f.path,&f.info,&error) && repository.saveDraft(draft,&error),error);
    repository.closeProject(); require(c.openProject(f.path),c.errorMessage());
    compareDefault(0);
    std::cout << "PASS editor and actual subtitle default placement with visible, hidden and stale neighbours\n";
}
void actualWorker(const QString& probe,const QString& worker)
{
    Fixture f; f.save(f.request()); const auto draft = f.draft(); QString error; std::atomic_bool cancelled{false};
    auto session = std::make_shared<media::SequenceMediaSession>(); require(session->prepare(f.info,draft,f.version,probe,cancelled,&error),error);
    media::SequenceRenderSnapshot snapshot; require(media::makeSequenceRenderSnapshot(*session,&snapshot,&error) && snapshot.subtitles.size() == 1,error);
    QByteArray encoded; media::SequenceRenderSnapshot decoded;
    require(media::encodeSequenceRenderSnapshot(snapshot,&encoded,&error) && QJsonDocument::fromJson(encoded)["formatVersion"] == 5
        && media::decodeSequenceRenderSnapshot(encoded,&decoded,&error) && decoded.subtitles == snapshot.subtitles,error);
    media::SequencePictureRequest request; request.snapshot = snapshot; request.endFrame = 50; request.displaySize = {320,180};
    require(media::sequencePictureCacheKey(request,QByteArray(32,'r')).isEmpty(),"font-dependent subtitle frame reused cache");
    auto invalid = snapshot; invalid.subtitles[0].style.x += .1;
    require(!media::validateSequenceRenderSnapshot(invalid,&error),"render style detached from binding");
    invalid = snapshot; invalid.subtitles[0].cues[0].endSample += 48000;
    require(!media::validateSequenceRenderSnapshot(invalid,&error),"render cue escaped source mapping");
    media::SequencePreviewPlan plan;
    require(media::makeSequencePreviewPlan(f.sequence(),0,-1,320,&plan,&error) && plan.endFrame == 50,error);
    media::SequencePictureSnapshot picture;
    require(picture.prepare(worker,session,0,50,cancelled,&error,60000,media::maximumSequencePictureBytes,{320,180}),error);
    media::SequenceVideoFrame frame; require(picture.readFrame(25,cancelled,&frame,&error),error);
    const QImage image(reinterpret_cast<const uchar*>(frame.rgba64.constData()),320,180,320*8,QImage::Format_RGBA64);
    require(std::abs(image.pixelColor(40,40).red()-128) <= 1 && image.pixelColor(20,20) == QColor(Qt::black),"isolated subtitle animation middle frame wrong");
    require(picture.verifySources(cancelled,&error),error);
    auto stale = draft; stale.subtitleTracks[0].revisionId = id(); SequenceInputPlan stalePlan;
    require(collectSequenceInputs(stale,f.version,&stalePlan,&error) && stalePlan.subtitles.isEmpty(),"stale subtitle mapping burned old text");
    auto hidden = draft; hidden.editSequences[0].subtitleBindings[0].visible = false;
    require(collectSequenceInputs(hidden,f.version,&stalePlan,&error) && stalePlan.subtitles.isEmpty(),"hidden subtitles rendered");
    require(f.c.bindEditSequenceSubtitles(f.snapshot(),f.bindingId,f.trackId,1000,2000,48000),f.c.errorMessage());
    SequenceInputPlan cropped; require(collectSequenceInputs(f.draft(),f.version,&cropped,&error) && cropped.subtitles[0].cues[0].contentOffsetSamples == 48000,error);
    std::cout << "PASS isolated subtitle-only sequence, actual half-opacity pixels, strict snapshot, stale/hidden exclusion and crop phase\n";
}
}
int main(int argc,char** argv)
{
    QGuiApplication application(argc,argv); QTemporaryDir settings;
    QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,settings.path());
    try { require(argc == 3,"probe and picture worker required"); transactions(); migration(); defaultPlacement(); actualWorker(QString::fromLocal8Bit(argv[1]),QString::fromLocal8Bit(argv[2])); return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
