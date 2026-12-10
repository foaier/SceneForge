#include "../src/media/audiosignalcheckcontroller.h"
#include "../src/media/dialogueaudiojob.h"
#include "../src/media/dialoguecandidate.h"
#include "../src/project/projectcontroller.h"
#include "highresolutionwavefixture.h"
#include "mp3fixture.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <bit>
#include <cmath>
#include <numbers>
#include <iostream>
#include <limits>
#include <source_location>
#include <stdexcept>

using namespace sceneforge;
namespace {
void require(bool ok, const QString& message, const std::source_location location = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(location.line()) + ": " + message).toStdString()); }
void waitFor(const std::function<bool()>& done)
{
    QElapsedTimer time; time.start();
    while (!done() && time.elapsed() < 20000) { QEventLoop loop; QTimer::singleShot(5, &loop, &QEventLoop::quit); loop.exec(); }
    require(done(), "Async deadline");
}
bool rule(const QVariantMap& report, const QString& name)
{ for (const auto& v : report.value("findings").toList()) if (v.toMap().value("rule") == name) return true; return false; }
QByteArray bytes(const QString& path) { QFile f(path); require(f.open(QIODevice::ReadOnly), f.errorString()); return f.readAll(); }
void sample(QByteArray* pcm, double value, int bits, bool floating = false)
{
    quint32 raw = floating ? std::bit_cast<quint32>(float(value)) : bits == 8 ? quint32(std::lround(value * 128) + 128)
        : quint32(qint64(std::llround(value * std::ldexp(1.0, bits - 1))));
    for (int i = 0; i < bits/8; ++i) pcm->append(char((raw >> (8*i)) & 255));
}
media::SignalAnalysisResult analyze(const QString& path, const QByteArray& data, qint64 first, qint64 end, std::atomic_bool& cancelled,
    const std::function<void(int)>& progress = {})
{
    require(writeWaveFixture(path, data), "fixture write"); media::WaveAudioInfo info; QString error;
    require(media::probeWaveAudio(path, &info, &error), error);
    return media::analyzePcmSignal(path, info, first, end, cancelled, progress);
}
void numeric(const QString& root)
{
    std::atomic_bool stop(false); const auto path = QDir(root).filePath("数值.wav");
    for (const int bits : {8,16,24,32}) for (const bool floating : {false,true}) {
        if (floating && bits != 32) continue;
        for (const int channels : {1,2}) {
            QByteArray pcm;
            for (int frame=0;frame<16000;++frame) for(int channel=0;channel<channels;++channel)
                sample(&pcm, (frame%2 == channel ? .5 : -.5), bits, floating);
            const auto result = analyze(path, highResolutionWave(pcm,bits,floating,false,0,channels,8000),800,15200,stop);
            require(result.success && result.report.value("findings").toList().isEmpty(), result.error);
            for (const auto& v : result.report.value("channels").toList()) {
                const auto ch=v.toMap(); require(ch.value("peak").toDouble()==.5 && ch.value("rms").toDouble()==.5
                    && std::abs(ch.value("rmsDbfs").toDouble()+6.020599913)<1e-8
                    && ch.contains("kWeightedLufs")
                    && std::abs(ch.value("truePeak").toDouble()-.5)<1e-8
                    && ch.value("quietFrames").toLongLong()==0,
                    "Numerical RMS/peak/channel independence mismatch");
            }
            require(result.report.value("integratedLoudnessAvailable").toBool()
                && result.report.value("loudnessMethod").toString().contains("BS.1770-4")
                && std::abs(result.report.value("truePeak").toDouble()-.5)<1e-8,
                "Integrated loudness method or true-peak summary was not reported");
        }
    }
    // BS.1770 calibration: a 1 kHz sine at -23 dBFS RMS measures approximately -23 LUFS.
    QByteArray tone;
    constexpr int toneFrames = 48000;
    constexpr double tonePeak = 1.4142135623730951 * 0.0707945784384138;
    for (int frame = 0; frame < toneFrames; ++frame) {
        const auto value = tonePeak * std::sin(2.0 * std::numbers::pi * 1000.0 * frame / 48000.0);
        sample(&tone, value, 32, true);
    }
    auto monoTone = analyze(path, highResolutionWave(tone, 32, true, false, 0, 1, 48000), 0, toneFrames, stop);
    require(monoTone.success && monoTone.report.value("integratedLoudnessAvailable").toBool()
        && std::abs(monoTone.report.value("integratedLufs").toDouble() + 23.05) < 0.1,
        "BS.1770 1 kHz/-23 LUFS calibration outside tolerance: "
            + QString::number(monoTone.report.value("integratedLufs").toDouble(), 'f', 3));
    QByteArray stereoTone;
    for (int frame = 0; frame < toneFrames; ++frame) {
        const auto value = tonePeak * std::sin(2.0 * std::numbers::pi * 1000.0 * frame / 48000.0);
        sample(&stereoTone, value, 32, true); sample(&stereoTone, value, 32, true);
    }
    const auto stereoMeasured = analyze(path, highResolutionWave(stereoTone, 32, true, false, 0, 2, 48000), 0, toneFrames, stop);
    require(stereoMeasured.success
        && std::abs(stereoMeasured.report.value("integratedLufs").toDouble()
            - monoTone.report.value("integratedLufs").toDouble() - 10.0 * std::log10(2.0)) < 0.02,
        "BS.1770 stereo channel energy weighting mismatch");
    QByteArray gatedTone;
    for (int frame = 0; frame < toneFrames * 4; ++frame) {
        const auto amplitude = frame < toneFrames ? tonePeak : tonePeak * 1e-4;
        const auto value = amplitude * std::sin(2.0 * std::numbers::pi * 1000.0 * frame / 48000.0);
        sample(&gatedTone, value, 32, true);
    }
    const auto gated = analyze(path, highResolutionWave(gatedTone, 32, true), 0, toneFrames * 4, stop);
    require(gated.success && gated.report.value("loudnessBlocks").toLongLong() >= 4
        && gated.report.value("loudnessBlocks").toLongLong() <= 11
        && std::abs(gated.report.value("integratedLufs").toDouble()
            - monoTone.report.value("integratedLufs").toDouble()) < 1.0,
        "Absolute/relative loudness gating included quiet tail");
    const auto tooShort = analyze(path, highResolutionWave(QByteArray(4, '\0'), 32, true), 0, 1, stop);
    require(tooShort.success && !tooShort.report.value("integratedLoudnessAvailable").toBool()
        && tooShort.report.value("integratedLufs").isNull(), "Short signal claimed integrated loudness");

    QByteArray pcm;
    for(int frame=0;frame<24000;++frame) { sample(&pcm,frame>=4000 && frame<20000 ? 0 : .5,16); sample(&pcm,0,16); }
    auto result=analyze(path,highResolutionWave(pcm,16,false,false,0,2,8000),1600,22400,stop);
    require(result.success && rule(result.report,"silent") && rule(result.report,"quiet_interval"), result.error);
    const auto left=result.report.value("channels").toList()[0].toMap(), right=result.report.value("channels").toList()[1].toMap();
    require(left.value("longestQuietStartFrame")==4000 && left.value("longestQuietFrames")==16000 && left.value("quietFrames")==16000,
        "Quiet run crossing blocks or source-relative offset wrong");
    require(right.value("rmsDbfs").isNull() && right.value("quietFrames")==20800, "Silent channel claimed finite dB or lost frames");
    for(const int bits:{8,16,24,32}) {
        pcm.clear(); sample(&pcm,-1,bits); sample(&pcm,1-std::ldexp(1.0,1-bits),bits); sample(&pcm,0,bits);
        result=analyze(path,highResolutionWave(pcm,bits,false,false,0,1,8000),0,3,stop);
        require(result.success && rule(result.report,"full_scale") && result.report.value("channels").toList()[0].toMap().value("fullScaleSamples")==2,
            "Asymmetric integer rails not counted");
    }
    pcm.clear(); sample(&pcm,-1,32); sample(&pcm,1-std::ldexp(1.0,-23),32);
    result=analyze(path,highResolutionWave(pcm,32,false,true,24,1,96000),0,2,stop);
    require(result.success && result.report.value("channels").toList()[0].toMap().value("fullScaleSamples")==2,"Valid-bit positive rail wrong");
    result=analyze(path,highResolutionWave(QByteArray(4,'\0'),16,false,true,1,1,8000),0,2,stop);
    require(result.success && rule(result.report,"silent") && !rule(result.report,"full_scale")
        && result.report.value("channels").toList()[0].toMap().value("fullScaleSamples")==0,
        "One-bit zero samples were incorrectly flagged as full-scale");
    pcm.clear(); for(const double value:{2.0,-1.5,.25}) sample(&pcm,value,32,true);
    result=analyze(path,highResolutionWave(pcm,32,true),0,3,stop);
    require(result.success && rule(result.report,"over_full_scale") && result.report.value("channels").toList()[0].toMap().value("peak")==2,
        "Float over-range clamped before measurement");
    pcm.clear(); for(int i=0;i<8000;++i) sample(&pcm,i%2?.002:-.002,32,true);
    result=analyze(path,highResolutionWave(pcm,32,true,false,0,1,8000),0,8000,stop);
    require(result.success && rule(result.report,"low_level") && !rule(result.report,"silent"),"Weak nonzero signal misclassified");
    pcm.clear(); sample(&pcm,std::numeric_limits<float>::quiet_NaN(),32,true);
    result=analyze(path,highResolutionWave(pcm,32,true),0,1,stop); require(!result.success && result.report.isEmpty(),"Non-finite sample accepted");
    const auto longWave=highResolutionWave(QByteArray(80000*2,'\0'),16,false,false,0,1,8000);
    result=analyze(path,longWave,0,80000,stop,[&](int percent){ if(percent>=10) stop.store(true); });
    require(!result.success && result.report.isEmpty(),"Cancellation returned partial measurements");
    stop.store(false); media::WaveAudioInfo info; QString error; require(media::probeWaveAudio(path,&info,&error),error);
    require(!media::analyzePcmSignal(path,info,-1,2,stop).success && !media::analyzePcmSignal(path,info,0,80001,stop).success,"Invalid range accepted");
    result=media::analyzePcmSignal(path,info,0,80000,stop,[&](int percent){ if(percent==10){QFile f(path);require(f.open(QIODevice::ReadWrite)&&f.resize(info.dataOffset+info.frameBytes*8000),"truncate");} });
    require(!result.success && result.report.isEmpty(),"Short read returned successful partial result");
    // 超过短片段播放器的 32 MiB 边界，验证检查器按块覆盖首尾而非截取前段。
    const qint64 longFrames=4500000;
    pcm=QByteArray(longFrames*8,'\0');
    QByteArray edge; sample(&edge,.5,32,true); sample(&edge,-.25,32,true);
    pcm.replace(0,edge.size(),edge); pcm.replace(pcm.size()-edge.size(),edge.size(),edge);
    int updates=0, last=-1;
    result=analyze(path,highResolutionWave(pcm,32,true,false,0,2,96000),0,longFrames,stop,[&](int percent){
        require(percent>last && percent<=100,"Progress did not advance monotonically"); last=percent; ++updates;
    });
    require(result.success && result.report.value("frameCount")==longFrames && last==100 && updates>2,result.error);
    const auto longLeft=result.report.value("channels").toList()[0].toMap();
    const auto longRight=result.report.value("channels").toList()[1].toMap();
    require(longLeft.value("peak")==.5 && longRight.value("peak")==.25
        && std::abs(longLeft.value("rms").toDouble()-std::sqrt(.5/double(longFrames)))<1e-12
        && longLeft.value("longestQuietStartFrame")==1 && longLeft.value("longestQuietFrames")==longFrames-2,
        "Long analysis lost an edge, channel, or quiet interval");
    QByteArray raw; for(const double value:{0.0,.5,-1.0}) { sample(&raw,value,16); sample(&raw,0,16); }
    const auto rawPath=QDir(root).filePath("isolated-mix.pcm"); QFile rawFile(rawPath);
    require(rawFile.open(QIODevice::WriteOnly)&&rawFile.write(raw)==raw.size(),"raw PCM fixture"); rawFile.close();
    const media::WaveAudioInfo rawInfo{2,48000,16,4,3,0,12,false,0};
    result=media::analyzeRawPcmSignal(rawPath,rawInfo,stop);
    require(result.success&&rule(result.report,"full_scale")&&rule(result.report,"silent")
        &&result.report.value("channels").toList()[0].toMap().value("firstFullScaleFrame")==2,
        "Raw mixed PCM analysis lost a channel or exact sequence-local peak location");
    auto wrongRawInfo=rawInfo; wrongRawInfo.dataBytes=8;
    result=media::analyzeRawPcmSignal(rawPath,wrongRawInfo,stop);
    require(!result.success&&result.report.isEmpty(),"Raw mixed PCM length mismatch accepted");
    std::cout<<"PASS PCM precision/channels, absolute quiet ranges, integer/float rails, silence/weak signals, bounded reading and cancellation\n";
}
void workflow(const QString& root)
{
    project::ProjectController c; media::AudioSignalCheckController check(&c); std::atomic_bool stop(false);
    require(c.setLibraryRoot(root)&&c.createProject("Signal",{},"series"),c.errorMessage());
    require(c.saveDialogueLine(c.newDialogueSnapshot(),{{"text","天亮后见。"},{"language","中文"},{"speakerKind","narration"},{"characterId",""},{"delivery",QVariantMap{}}}),c.errorMessage());
    const auto line=c.dialogueLines().first().toMap().value("id").toString();
    const auto episode=c.currentEpisodeId(); require(c.createEpisode("Second"),c.errorMessage());
    const auto otherEpisode=c.currentEpisodeId(); require(c.selectEpisode(episode),c.errorMessage());
    c.retrySave(); waitFor([&]{return c.saveStatus()=="saved"||c.saveStatus()=="failed";}); require(c.saveStatus()=="saved",c.errorMessage());
    const auto path=QDir(root).filePath("声音.wav"), mp3=QDir(root).filePath("压缩.mp3");
    require(writeWaveFixture(path,highResolutionWave(QByteArray(48000*4*2,'\0'),32,true,true,0,2)) && writeSilentMp3(mp3),"workflow fixtures");
    for(const auto& source:{path,mp3}) {
        const auto imported=media::importDialogueRecording(c.currentProjectPath(),source,stop);
        require(imported.success&&c.appendDialogueRecording(c.dialogueAudioSnapshot(line),imported.asset,imported.format,"待检查","本人样例","unknown",{}),imported.error+c.errorMessage());
        const auto before=c.dialogueAudioSnapshot(line), candidate=before.value("candidates").toList().last().toMap();
        const auto id=candidate.value("id").toString(), originalPath=QDir(c.currentProjectPath()).filePath(candidate.value("asset").toMap().value("relativePath").toString());
        const auto original=bytes(originalPath);
        require(check.prepare("dialogue",line,id)&&check.start()&&c.audioIoBusy()&&!c.closeProject(),check.message());
        waitFor([&]{return !check.busy();}); require(!check.report().isEmpty()&&rule(check.report(),"silent")&&!c.audioIoBusy(),check.message());
        require(c.dialogueAudioSnapshot(line)==before && bytes(originalPath)==original,"Read-only check changed input/state");
        require(c.editDialogueAudio(c.dialogueAudioSnapshot(line),id,{{"title","改名"}})&&check.report().isEmpty()&&!check.start(),"Stale report or selection kept");
        require(check.prepare("dialogue",line,id)&&check.start(),check.message()); check.cancel(); waitFor([&]{return !check.busy();});
        require(check.report().isEmpty() && !c.audioIoBusy(),"Cancelled report retained or IO lock leaked");
        auto changed=original; changed[changed.size()-1]^=1; require(writeWaveFixture(originalPath,changed),"tamper fixture");
        require(check.prepare("dialogue",line,id)&&check.start(),check.message()); waitFor([&]{return !check.busy();});
        require(check.report().isEmpty()&&!check.message().isEmpty(),"Same-size source corruption accepted");
        require(writeWaveFixture(originalPath,original),"restore fixture");
        project::DialogueAudioDraft clip; QString error;
        require(media::decodeDialogueCandidate(candidate,&clip,&error),error);
        const auto result=media::checkAudioSignal(c.currentProjectPath(),candidate.value("asset").toMap(),clip,stop,[&](int){
            require(writeWaveFixture(originalPath,changed),"change during scan");
        });
        require(!result.success&&result.report.isEmpty(),"Changed original after scan retained successful report");
        require(writeWaveFixture(originalPath,original),"restore source");
        require(check.prepare("dialogue",line,id)&&check.start(),check.message());
        require(!c.editDialogueAudio(c.dialogueAudioSnapshot(line),id,{{"title","任务中改名"}}),"IO guard allowed candidate change");
        require(c.selectEpisode(otherEpisode),c.errorMessage());
        waitFor([&]{return !check.busy();}); require(check.report().isEmpty(),"Changed episode retained asynchronous result");
        require(c.selectEpisode(episode),c.errorMessage());
    }
    require(!check.prepare("other",line,"missing")&&!check.start(),"Unknown kind accepted");
    require(c.saveSoundCue(c.soundCueSnapshot({}),{{"title","雨声"},{"category","ambience"},{"gain",0.0},{"muted",true}}),c.errorMessage());
    const auto cue=c.soundCues().first().toMap().value("id").toString();
    QByteArray sound;
    for(int frame=0;frame<48000;++frame) { sample(&sound,frame%2?.5:-.5,32,true); sample(&sound,.25,32,true); }
    require(writeWaveFixture(path,highResolutionWave(sound,32,true,true,0,2)),"Non-silent sound fixture");
    const auto imported=media::importSoundRecording(c.currentProjectPath(),path,stop);
    require(imported.success&&c.appendSoundRecording(c.soundCueSnapshot(cue),imported.asset,imported.format,"声音候选","自制","unknown",{}),imported.error+c.errorMessage());
    const auto snapshot=c.soundCueSnapshot(cue), candidate=snapshot.value("candidates").toList().first().toMap();
    const auto candidateId=candidate.value("id").toString();
    require(check.prepare("sound",cue,candidateId)&&check.start(),check.message()); waitFor([&]{return !check.busy();});
    require(!check.report().isEmpty()&&check.report().value("channelCount")==2 && c.soundCueSnapshot(cue)==snapshot,check.message());
    require(check.report().value("channels").toList()[0].toMap().value("rms")==.5
        && check.report().value("channels").toList()[1].toMap().value("rms")==.25 && !rule(check.report(),"silent"),
        "Sound measurement applied the cue mute or zero gain to the source");
    require(c.editSoundCandidate(c.soundCueSnapshot(cue),candidateId,{{"firstFrame",4800},{"endFrame",24000}})&&check.report().isEmpty(),"Clip change did not invalidate report");
    require(check.prepare("sound",cue,candidateId)&&check.start(),check.message()); waitFor([&]{return !check.busy();});
    require(check.report().value("firstFrame")==4800 && check.report().value("endFrame")==24000,"Sound clip range ignored");
    require(c.closeProject()&&check.report().isEmpty(),"Closed project retained signal report");
    std::cout<<"PASS real WAV/MP3 source verification, dialogue/sound ranges, cancellation, scope invalidation, original/state preservation\n";
}
}
int main(int argc,char** argv)
{
    QCoreApplication app(argc,argv); QTemporaryDir root;
    QCoreApplication::setOrganizationName("SceneForgeTests"); QCoreApplication::setApplicationName("AudioSignalCheckTests");
    QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,root.filePath("settings"));
    QSettings::setPath(QSettings::IniFormat,QSettings::SystemScope,root.filePath("system"));
    try { numeric(root.path()); workflow(root.path()); return 0; }
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
