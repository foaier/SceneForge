#include "../../src/platform/nativespeech.h"
#include "../../src/media/waveaudio.h"
#include "../../src/media/speechplan.h"
#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>
#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <vector>
#ifdef Q_OS_WIN
#include <windows.h>
#include <sapi.h>
#endif

using namespace sceneforge;
namespace {
void require(bool ok, const QString& message) { if (!ok) throw std::runtime_error(message.toStdString()); }
#ifdef Q_OS_WIN
template<class T> struct Release { void operator()(T* p) const { if (p) p->Release(); } };
template<class T> using Owner = std::unique_ptr<T, Release<T>>;
constexpr GUID waveId{0xc31adbae,0x527f,0x4ff5,{0xa2,0x30,0xf6,0x2b,0xb6,0x1f,0xf7,0x0c}};
QByteArray synthesize(const platform::NativeSpeechVoice& selected, const QString& text, bool xml)
{
    QTemporaryDir output; require(output.isValid(), "temporary directory");
    const auto path = output.filePath("expression.wav");
    ISpVoice* rawVoice = nullptr; ISpStream* rawStream = nullptr; ISpObjectToken* rawToken = nullptr;
    require(SUCCEEDED(CoCreateInstance(CLSID_SpVoice,nullptr,CLSCTX_INPROC_SERVER,IID_ISpVoice,reinterpret_cast<void**>(&rawVoice))), "create voice");
    Owner<ISpVoice> voice(rawVoice);
    require(SUCCEEDED(CoCreateInstance(CLSID_SpObjectToken,nullptr,CLSCTX_INPROC_SERVER,IID_ISpObjectToken,reinterpret_cast<void**>(&rawToken))), "create token");
    Owner<ISpObjectToken> token(rawToken);
    require(SUCCEEDED(token->SetId(nullptr,reinterpret_cast<LPCWSTR>(selected.id.utf16()),FALSE)) && SUCCEEDED(voice->SetVoice(token.get())), "select voice");
    require(SUCCEEDED(CoCreateInstance(CLSID_SpStream,nullptr,CLSCTX_INPROC_SERVER,IID_ISpStream,reinterpret_cast<void**>(&rawStream))), "create stream");
    Owner<ISpStream> stream(rawStream);
    WAVEFORMATEX format{}; format.wFormatTag=WAVE_FORMAT_PCM; format.nChannels=1; format.nSamplesPerSec=16000;
    format.wBitsPerSample=16; format.nBlockAlign=2; format.nAvgBytesPerSec=32000;
    require(SUCCEEDED(stream->BindToFile(reinterpret_cast<LPCWSTR>(path.utf16()),SPFM_CREATE_ALWAYS,&waveId,&format,0)), "bind temporary WAV");
    require(SUCCEEDED(voice->SetOutput(stream.get(),FALSE)), "set file output");
    // 探索只使用本文件写死的标签；实际产品必须从有界结构生成并转义文本。
    const auto flags = SPF_ASYNC | (xml ? SPF_IS_XML | SPF_PARSE_SAPI : SPF_IS_NOT_XML);
    const auto started = voice->Speak(reinterpret_cast<LPCWSTR>(text.utf16()),flags,nullptr);
    const auto done = SUCCEEDED(started) ? voice->WaitUntilDone(10000) : started;
    voice->Speak(nullptr,SPF_ASYNC|SPF_PURGEBEFORESPEAK,nullptr); voice->WaitUntilDone(1000); voice.reset();
    const auto closed = stream->Close(); stream.reset();
    require(SUCCEEDED(started) && done == S_OK && SUCCEEDED(closed), "expression generation failed");
    media::WaveAudioInfo info; QString error; QByteArray pcm;
    require(media::probeWaveAudio(path,&info,&error) && media::readWaveAudioFrames(path,info,0,info.frameCount,&pcm,&error),error);
    require(pcm != QByteArray(pcm.size(),'\0'), "silent result"); return pcm;
}
double medianPitch(const QByteArray& pcm)
{
    std::vector<double> values;
    const auto sample = [&](qsizetype i) { return double(qFromLittleEndian<qint16>(pcm.constData()+i*2)); };
    constexpr int window=640;
    for (qsizetype first=0; first+window<pcm.size()/2; first+=160) {
        double energy=0; for(int i=0;i<window;++i) energy+=sample(first+i)*sample(first+i);
        if (energy/window<40000) continue;
        double best=0; int lag=0;
        for(int delta=32;delta<=200;++delta) {
            double cross=0,a=0,b=0;
            for(int i=0;i<window-delta;++i) { const auto x=sample(first+i), y=sample(first+i+delta); cross+=x*y; a+=x*x; b+=y*y; }
            const auto correlation=a>0&&b>0?cross/std::sqrt(a*b):0;
            if(correlation>best) { best=correlation; lag=delta; }
        }
        if(best>.75&&lag) values.push_back(16000.0/lag);
    }
    if(values.empty()) return 0;
    std::sort(values.begin(),values.end()); return values[values.size()/2];
}
void verify()
{
    std::atomic_bool stop(false); const auto available=platform::installedNativeSpeechVoices(stop);
    require(!available.voices.isEmpty(),available.error+" no voices");
    for(const auto& voice:available.voices) {
        const auto text=voice.language.startsWith("zh")?QStringLiteral("明天早上，我们一起到车站。") : QStringLiteral("Tomorrow morning, we will go to the station together.");
        const auto escaped=text.toHtmlEscaped();
        const auto plain=synthesize(voice,text,false), xml=synthesize(voice,escaped,true);
        const auto zero=synthesize(voice,"<pitch absmiddle=\"0\">"+escaped+"</pitch>",true);
        const auto shortText=voice.language.startsWith("zh")?QStringLiteral("明天早上见。") : QStringLiteral("See you tomorrow morning.");
        const auto shortPlain=synthesize(voice,shortText,false), shortZero=synthesize(voice,"<pitch absmiddle=\"0\">"+shortText+"</pitch>",true);
        std::cout<<"NEUTRAL "<<voice.language.toStdString()<<" explicit_zero_same="<<(zero==plain)
            <<" short_same="<<(shortPlain==shortZero)<<" short_plain_bytes="<<shortPlain.size()<<" short_zero_bytes="<<shortZero.size()<<'\n';
        QTemporaryDir product;
        const auto plan=media::defaultSpeechPlan(shortText,voice.language);
        const auto neutralResult=platform::synthesizeNativeSpeechPlan(voice,shortText,0,plan,product.filePath("neutral.wav"),stop);
        const auto plainResult=platform::synthesizeNativeSpeech(voice,shortText,0,product.filePath("plain.wav"),stop);
        media::WaveAudioInfo neutralInfo,plainInfo; QString productError; QByteArray neutralPcm,plainPcm;
        require(neutralResult.success&&plainResult.success,neutralResult.error+plainResult.error);
        require(media::probeWaveAudio(product.filePath("neutral.wav"),&neutralInfo,&productError)
            &&media::probeWaveAudio(product.filePath("plain.wav"),&plainInfo,&productError)
            &&media::readWaveAudioFrames(product.filePath("neutral.wav"),neutralInfo,0,neutralInfo.frameCount,&neutralPcm,&productError)
            &&media::readWaveAudioFrames(product.filePath("plain.wav"),plainInfo,0,plainInfo.frameCount,&plainPcm,&productError),productError);
        std::cout<<"PRODUCT_NEUTRAL "<<voice.language.toStdString()<<" same="<<(neutralPcm==plainPcm)
            <<" plain_bytes="<<plainPcm.size()<<" neutral_bytes="<<neutralPcm.size()<<" xml="<<media::speechPlanXml(plan,&productError).toStdString()<<'\n';
        const auto pause=synthesize(voice,"<silence msec=\"600\"/>"+escaped+"<silence msec=\"800\"/>",true);
        const auto high=synthesize(voice,"<pitch absmiddle=\"8\">"+escaped+"</pitch>",true);
        const auto low=synthesize(voice,"<pitch absmiddle=\"-8\">"+escaped+"</pitch>",true);
        const auto emphasis=synthesize(voice,"<emph>"+escaped+"</emph>",true);
        const auto pitchLow=medianPitch(low), pitchHigh=medianPitch(high);
        require(pitchLow>0 && pitchHigh>pitchLow*1.15 && emphasis!=xml,"pitch/emphasis did not change actual output");
        const auto extra=double(pause.size()-xml.size())/32;
        require(std::abs(extra-1400)<10,"silence duration not honored");
        require(pause.first(600*32)==QByteArray(600*32,'\0') && pause.last(800*32)==QByteArray(800*32,'\0'),"silence not at boundaries");
        std::cout<<"VOICE "<<voice.language.toStdString()<<" plain_ms="<<double(plain.size())/32<<" xml_ms="<<double(xml.size())/32
            <<" pause_extra_ms="<<extra<<" pitch_plain="<<medianPitch(xml)<<" pitch_low="<<medianPitch(low)<<" pitch_high="<<medianPitch(high)
            <<" emphasis_changed="<<(emphasis!=xml)<<" emphasis_ms="<<double(emphasis.size())/32<<'\n';
        // 用户文本中的标签即使进入 XML 模式，也必须仍然是普通可朗读文本。
        const QString literal="<silence msec=\"5000\"/> & literal text";
        const auto safe=synthesize(voice,literal.toHtmlEscaped(),true), direct=synthesize(voice,literal,false);
        require(safe==direct,"escaped user text did not preserve plain-text speech");
    }
}
void inspectNativeBoundaries()
{
    std::atomic_bool stop(false);
    const auto available=platform::installedNativeSpeechVoices(stop);
    for(const auto& voice:available.voices) {
        QTemporaryDir output;
        const auto text=voice.language.startsWith("zh")?QStringLiteral("明天早上见。") : QStringLiteral("See you tomorrow morning.");
        const auto read=[&](const QString& name,const QVariantMap& plan) {
            const auto path=output.filePath(name+".wav");
            const auto result=platform::synthesizeNativeSpeechPlan(voice,text,0,plan,path,stop);
            media::WaveAudioInfo info; QString error; QByteArray pcm;
            require(result.success,result.error);
            require(media::probeWaveAudio(path,&info,&error)&&media::readWaveAudioFrames(path,info,0,info.frameCount,&pcm,&error),error);
            return pcm;
        };
        const auto first=read("plain1",{}), second=read("plain2",{}), neutral=read("neutral",media::defaultSpeechPlan(text,voice.language));
        double difference=0,energy=0; int peak=0;
        for(qsizetype i=0;i<std::min(first.size(),second.size());i+=2) {
            const int a=qFromLittleEndian<qint16>(first.constData()+i), b=qFromLittleEndian<qint16>(second.constData()+i);
            difference+=double(a-b)*(a-b); energy+=double(a)*a; peak=std::max(peak,std::abs(a-b));
        }
        std::cout<<"NATIVE_BOUNDARY "<<voice.language.toStdString()<<" repeated_plain_same="<<(first==second)
            <<" neutral_same="<<(second==neutral)<<" first_bytes="<<first.size()<<" second_bytes="<<second.size()<<" neutral_bytes="<<neutral.size()
            <<" relative_rms_difference="<<(energy?std::sqrt(difference/energy):0)<<" peak_difference="<<peak<<'\n';
    }
}
#endif
}
int main(int argc,char** argv)
{
    QCoreApplication app(argc,argv);
#ifdef Q_OS_WIN
    try { inspectNativeBoundaries(); } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
    const auto runtime=CoInitializeEx(nullptr,COINIT_MULTITHREADED); if(FAILED(runtime)) return 1;
    int code=0; try { verify(); } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; code=1; }
    CoUninitialize(); return code;
#else
    return 77;
#endif
}
