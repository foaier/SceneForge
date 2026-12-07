#include "../src/media/dialoguemediabatchcontroller.h"
#include "../src/media/dialogueaudiojob.h"
#include "../src/project/projectcontroller.h"
#include "highresolutionwavefixture.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <iostream>
#include <source_location>
#include <stdexcept>

using namespace sceneforge;
namespace {
void require(bool ok, const QString& message, const std::source_location where = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(where.line())+": "+message).toStdString()); }
void waitFor(const std::function<bool()>& done)
{
    QElapsedTimer timer; timer.start();
    while (!done() && timer.elapsed()<15000) { QEventLoop loop; QTimer::singleShot(5,&loop,&QEventLoop::quit); loop.exec(); }
    require(done(),"async deadline");
}
QVariantMap row(const QVariantList& rows,const QString& line)
{ for(const auto& v:rows) if(v.toMap().value("lineId")==line) return v.toMap(); throw std::runtime_error("missing row"); }
bool finding(const QVariantMap& r,const QString& rule)
{ for(const auto& v:r.value("findings").toList()) if(v.toMap().value("rule")==rule) return true; return false; }
void verify(const QString& root)
{
    project::ProjectController c; media::DialogueMediaBatchController batch(&c); std::atomic_bool cancelled(false);
    require(c.setLibraryRoot(root)&&c.createProject("仅录音检查",{},"series"),c.errorMessage());
    const auto firstEpisode=c.currentEpisodeId();
    require(c.createEpisode("另一个剧集"),c.errorMessage()); const auto otherEpisode=c.currentEpisodeId();
    require(c.selectEpisode(firstEpisode),c.errorMessage());
    const auto path=QDir(root).filePath("独立录音.wav");
    const auto wave=highResolutionWave(QByteArray(16000,'\0'),16,false,false,0,1,8000);
    require(writeWaveFixture(path,wave),"wave fixture");
    const auto add=[&](const QString& language,bool recorded) {
        require(c.saveDialogueLine(c.newDialogueSnapshot(),{{"text","Original line"},{"language",language},
            {"speakerKind","narration"},{"characterId",""},{"delivery",QVariantMap{}}}),c.errorMessage());
        const auto line=c.dialogueLines().last().toMap().value("id").toString();
        if(recorded) {
            const auto imported=media::importDialogueRecording(c.currentProjectPath(),path,cancelled);
            require(imported.success&&c.appendDialogueRecording(c.dialogueAudioSnapshot(line),imported.asset,imported.format,"录音","自制","unknown",{}),imported.error+c.errorMessage());
            const auto candidate=c.dialogueAudioSnapshot(line).value("candidates").toList().first().toMap().value("id").toString();
            require(c.editDialogueAudio(c.dialogueAudioSnapshot(line),candidate,{{"status","accepted"}}),c.errorMessage());
        }
        return line;
    };
    const auto first=add("中文",true),second=add("中文",true),missing=add("中文",false),english=add("English",true);
    const auto baseline=c.dialogueLines();
    require(batch.prepare("中文")&&batch.summary().value("readyCount")==0&&!batch.start(true),"Timing mode must still require an explicit link");
    require(batch.prepare("中文",true)&&!batch.start(false),"Signal batch needs explicit start");
    require(batch.summary().value("lineCount")==3&&batch.summary().value("readyCount")==2
        &&row(batch.rows(),missing).value("state")=="missing_audio","Audio-only scope omitted missing row or included English");
    require(batch.start(true)&&c.audioIoBusy()&&!c.closeProject(),batch.message()); waitFor([&]{return !batch.busy();});
    require(batch.summary().value("checkedCount")==2&&batch.summary().value("unavailableCount")==1
        &&batch.summary().value("finalVerificationComplete").toBool(),batch.message());
    const auto checked=row(batch.rows(),first);
    require(checked.value("sourcesVerified").toBool()&&checked.value("signalReport").toMap().value("frameCount")==8000
        &&finding(checked,"silent")&&!checked.contains("report")&&!checked.contains("comparison"),"Signal result confused with video/subtitle report");
    require(c.dialogueLines()==baseline,"Check changed original dialogue/candidate/link state");
    require(batch.prepare("english",true)&&batch.summary().value("lineCount")==1&&batch.start(true),batch.message());
    waitFor([&]{return !batch.busy();}); require(row(batch.rows(),english).value("sourcesVerified").toBool(),"Language isolation failed");

    const auto plan=media::planDialogueMediaBatch(c,"中文",true);
    const auto originalPath=QDir(c.currentProjectPath()).filePath(plan.entries[0].input.audioAsset.value("relativePath").toString());
    auto corrupt=wave; corrupt[corrupt.size()-1]^=1;
    require(writeWaveFixture(originalPath,corrupt),"tamper original");
    require(batch.prepare("中文",true)&&batch.start(true),batch.message()); waitFor([&]{return !batch.busy();});
    require(row(batch.rows(),first).value("state")=="failed"&&row(batch.rows(),second).value("sourcesVerified").toBool(),"Failed input swallowed other signal results");
    require(writeWaveFixture(originalPath,wave),"restore original");
    bool changed=false;
    auto result=media::checkDialogueMediaBatch(plan.entries,cancelled,[&](int index,const QVariantMap& item){
        if(index==0&&item.value("state")=="checked"&&!changed) { require(writeWaveFixture(originalPath,corrupt),"change after scan"); changed=true; }
    });
    require(changed&&result.finalVerificationComplete&&row(result.rows,first).value("state")=="source_changed"
        &&!row(result.rows,first).contains("signalReport")&&!row(result.rows,first).contains("findings")
        &&row(result.rows,second).value("sourcesVerified").toBool(),"Final digest retained changed signal measurement");
    require(writeWaveFixture(originalPath,wave),"restore original");
    result=media::checkDialogueMediaBatch(plan.entries,cancelled,[&](int index,const QVariantMap& item){
        if(index==0&&item.value("state")=="checked") cancelled.store(true);
    });
    require(!result.finalVerificationComplete&&row(result.rows,first).contains("signalReport")
        &&!row(result.rows,first).value("sourcesVerified").toBool()&&row(result.rows,second).value("state")=="not_checked",
        "Cancelled batch lost historical read or claimed all sources checked");
    cancelled.store(false);
    require(batch.prepare("中文",true)&&batch.start(true),batch.message()); batch.cancel(); waitFor([&]{return !batch.busy();});
    require(batch.summary().value("cancelled").toBool()&&!batch.summary().value("finalVerificationComplete").toBool()&&!c.audioIoBusy(),"Cancellation leaked lock or result");
    require(batch.prepare("中文",true),batch.message());
    const auto candidateId=plan.entries[0].input.audio.id;
    require(c.editDialogueAudio(c.dialogueAudioSnapshot(first),candidateId,{{"title","新标题"}}),c.errorMessage());
    require(batch.rows().isEmpty()&&!batch.start(true),"Stale plan allowed start");
    require(batch.prepare("中文",true)&&batch.start(true)&&c.selectEpisode(otherEpisode),batch.message()+c.errorMessage());
    waitFor([&]{return !batch.busy();}); require(batch.rows().isEmpty()&&!c.audioIoBusy(),"Late signal results crossed episode");
    std::cout<<"PASS audio-only language scope without video/subtitle, missing inputs, independent failure, source integrity, final verification, cancellation, stale plan and episode isolation\n";
}
}
int main(int argc,char** argv)
{
    QCoreApplication app(argc,argv); QTemporaryDir root;
    QCoreApplication::setOrganizationName("SceneForgeTests"); QCoreApplication::setApplicationName("AudioSignalBatchTests");
    QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,root.filePath("settings"));
    QSettings::setPath(QSettings::IniFormat,QSettings::SystemScope,root.filePath("system"));
    try { require(root.isValid(),"temporary directory"); verify(root.path()); return 0; }
    catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
