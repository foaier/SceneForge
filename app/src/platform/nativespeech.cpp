#include "nativespeech.h"
#include "../media/waveaudio.h"
#include "../media/speechplan.h"
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include "mediatemporarydirectory.h"
#include <memory>
#include <algorithm>
#include <vector>

#ifdef Q_OS_WIN
#include <windows.h>
#include <sapi.h>
#endif

namespace sceneforge::platform {
namespace {
constexpr qint64 maximumSpeechBytes = 64LL * 1024 * 1024;
#ifdef Q_OS_WIN
// Windows SDK sapi/sapiaut 中的 SpeechAudioFormatGUIDWave；MinGW 导入库未导出同名 GUID 变量。
constexpr GUID waveFormatId{0xc31adbae, 0x527f, 0x4ff5, {0xa2, 0x30, 0xf6, 0x2b, 0xb6, 0x1f, 0xf7, 0x0c}};
template<class T> struct ReleaseCom { void operator()(T* object) const { if (object) object->Release(); } };
template<class T> using ComOwner = std::unique_ptr<T, ReleaseCom<T>>;
struct SpeechRuntime {
    HRESULT code = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ~SpeechRuntime() { if (SUCCEEDED(code)) CoUninitialize(); }
};
QString comText(ISpDataKey* key, const wchar_t* name)
{
    wchar_t* raw = nullptr;
    if (FAILED(key->GetStringValue(name, &raw))) return {};
    const auto result = QString::fromWCharArray(raw); CoTaskMemFree(raw); return result;
}
QString failure(HRESULT code, const QString& operation)
{ return operation + QStringLiteral("（系统错误 0x%1）。").arg(quint32(code), 8, 16, QLatin1Char('0')); }
struct VoiceToken { NativeSpeechVoice info; ComOwner<ISpObjectToken> token; };
std::vector<VoiceToken> enumerateTokens(const std::atomic_bool& cancelled, QString* error)
{
    std::vector<VoiceToken> result;
    ISpObjectTokenCategory* categoryRaw = nullptr;
    auto code = CoCreateInstance(CLSID_SpObjectTokenCategory, nullptr, CLSCTX_INPROC_SERVER, IID_ISpObjectTokenCategory,
        reinterpret_cast<void**>(&categoryRaw)); ComOwner<ISpObjectTokenCategory> category(categoryRaw);
    if (SUCCEEDED(code)) code = category->SetId(L"HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Speech\\Voices", FALSE);
    IEnumSpObjectTokens* enumeratorRaw = nullptr;
    if (SUCCEEDED(code)) code = category->EnumTokens(nullptr, nullptr, &enumeratorRaw);
    ComOwner<IEnumSpObjectTokens> enumerator(enumeratorRaw);
    if (FAILED(code)) { *error = failure(code, QStringLiteral("无法读取 Windows 本机声音列表")); return {}; }
    for (int index = 0; index < 256 && !cancelled.load(); ++index) {
        ISpObjectToken* tokenRaw = nullptr; ULONG count = 0;
        code = enumerator->Next(1, &tokenRaw, &count); ComOwner<ISpObjectToken> token(tokenRaw);
        if (code == S_FALSE) break;
        if (FAILED(code) || count != 1 || !token) { *error = failure(code, QStringLiteral("声音列表读取不完整")); return {}; }
        ISpDataKey* attributesRaw = nullptr;
        if (FAILED(token->OpenKey(L"Attributes", &attributesRaw))) continue;
        ComOwner<ISpDataKey> attributes(attributesRaw);
        const auto engine = comText(token.get(), L"CLSID").toLower();
        // 两类系统桌面引擎经本机原型验证；不能将任意已注册 SAPI 插件声称为离线声音。
        if (comText(attributes.get(), L"Vendor") != "Microsoft"
            || (engine != "{c64501f6-e6e6-451f-a150-25d0839bc510}" && engine != "{179f3d56-1b0b-42b2-a962-59b7ef59fe1b}")) continue;
        wchar_t* idRaw = nullptr;
        if (FAILED(token->GetId(&idRaw))) continue;
        const auto id = QString::fromWCharArray(idRaw); CoTaskMemFree(idRaw);
        if (!id.startsWith("HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Speech\\Voices\\Tokens\\TTS_MS_", Qt::CaseInsensitive)) continue;
        const auto name = comText(attributes.get(), L"Name");
        bool languageValid = false;
        const auto lcid = comText(attributes.get(), L"Language").section(';', 0, 0).toUInt(&languageValid, 16);
        wchar_t locale[LOCALE_NAME_MAX_LENGTH]{};
        if (!languageValid || !LCIDToLocaleName(lcid, locale, LOCALE_NAME_MAX_LENGTH, 0) || name.isEmpty()) continue;
        result.push_back({{id, name, QString::fromWCharArray(locale), engine}, std::move(token)});
    }
    return result;
}
#endif
}
NativeSpeechVoices installedNativeSpeechVoices(const std::atomic_bool& cancelled)
{
    NativeSpeechVoices result;
    if (cancelled.load()) return result;
#ifdef Q_OS_WIN
    SpeechRuntime runtime;
    if (FAILED(runtime.code)) { result.error = failure(runtime.code, QStringLiteral("本机语音组件初始化失败")); return result; }
    auto tokens = enumerateTokens(cancelled, &result.error);
    if (!cancelled.load()) for (const auto& token : tokens) result.voices.append(token.info);
#else
    result.error = QStringLiteral("当前本机语音入口仅支持 Windows 系统桌面声音。");
#endif
    return result;
}
NativeSpeechResult synthesizeNativeSpeech(const NativeSpeechVoice& selected, const QString& text, int rate,
    const QString& destination, const std::atomic_bool& cancelled, const std::function<void()>& progress)
{ return synthesizeNativeSpeechPlan(selected, text, rate, {}, destination, cancelled, progress); }
NativeSpeechResult synthesizeNativeSpeechPlan(const NativeSpeechVoice& selected, const QString& text, int rate,
    const QVariantMap& plan, const QString& destination, const std::atomic_bool& cancelled, const std::function<void()>& progress)
{
    NativeSpeechResult result;
    const auto stop = [&] { result.cancelled = cancelled.load(); return result.cancelled; };
    if (stop()) return result;
    const bool structured = !plan.isEmpty();
    QString input = text;
    if (structured) {
        if (plan.value("sourceText") != text || !QStringList{"zh-CN", "en-US"}.contains(selected.language)) {
            result.error = QStringLiteral("朗读控制的原文已变化，或声音语言不在已验证的中文/英文范围内。"); return result;
        }
        input = media::speechPlanXml(plan, &result.error);
        if (input.isEmpty()) return result;
    }
    const QFileInfo output(destination);
    if (selected.id.isEmpty() || text.trimmed().isEmpty() || text.size() > 2000 || text.contains(QChar(0))
        || rate < -10 || rate > 10 || output.exists() || output.isSymLink() || !QFileInfo(output.absolutePath()).isDir()) {
        result.error = QStringLiteral("本机语音须选择可用声音、1–2000 字符台词、-10 至 10 语速，以及未占用的输出文件。"); return result;
    }
#ifdef Q_OS_WIN
    SpeechRuntime runtime;
    if (FAILED(runtime.code)) { result.error = failure(runtime.code, QStringLiteral("本机语音组件初始化失败")); return result; }
    auto tokens = enumerateTokens(cancelled, &result.error);
    auto found = std::find_if(tokens.begin(), tokens.end(), [&](const auto& item) { return item.info == selected; });
    if (stop() || !result.error.isEmpty()) return result;
    if (found == tokens.end()) { result.error = QStringLiteral("所选本机声音已不可用或信息变化，请刷新声音列表后重新确认。"); return result; }
    // 临时目录先构造，确保所有提前返回路径先释放 COM 文件句柄，再删除目录。
    MediaTemporaryDirectory temporary(QStringLiteral("speech-engine"));
    if (!temporary.isValid()) { result.error = QStringLiteral("无法创建本机语音临时目录。"); return result; }
    ISpVoice* voiceRaw = nullptr;
    auto code = CoCreateInstance(CLSID_SpVoice, nullptr, CLSCTX_INPROC_SERVER, IID_ISpVoice, reinterpret_cast<void**>(&voiceRaw));
    ComOwner<ISpVoice> voice(voiceRaw); ISpStream* streamRaw = nullptr;
    if (SUCCEEDED(code)) code = CoCreateInstance(CLSID_SpStream, nullptr, CLSCTX_INPROC_SERVER, IID_ISpStream, reinterpret_cast<void**>(&streamRaw));
    ComOwner<ISpStream> stream(streamRaw);
    if (FAILED(code)) { result.error = failure(code, QStringLiteral("无法创建本机语音生成器")); return result; }
    const auto temporaryPath = temporary.filePath("speech.wav");
    WAVEFORMATEX format{}; format.wFormatTag = WAVE_FORMAT_PCM; format.nChannels = 1; format.nSamplesPerSec = 16000;
    format.wBitsPerSample = 16; format.nBlockAlign = 2; format.nAvgBytesPerSec = 32000;
    // SAPI 的 WAV 只支持 CREATE_ALWAYS，因此仅写入本任务独占的临时目录。
    // 完成后用不覆盖既有文件的复制操作发布结果，不能直接交给引擎写用户目标。
    code = stream->BindToFile(reinterpret_cast<LPCWSTR>(temporaryPath.utf16()), SPFM_CREATE_ALWAYS, &waveFormatId, &format, 0);
    if (FAILED(code)) { result.error = failure(code, QStringLiteral("无法创建语音输出文件")); return result; }
    const auto finish = [&] {
        // 输出始终是文件流。终止队列后释放声音对象，不能切回默认扬声器。
        const auto purged = voice->Speak(nullptr, SPF_ASYNC | SPF_PURGEBEFORESPEAK, nullptr);
        const auto stopped = voice->WaitUntilDone(1000); voice.reset();
        const auto closed = stream->Close(); stream.reset();
        if (FAILED(purged) || stopped != S_OK) {
            result.success = false; result.error += QStringLiteral(" 系统语音队列未确认停止，输出未采用。");
        }
        if (FAILED(closed)) { result.success = false; result.error = failure(closed, QStringLiteral("语音输出未能完整关闭")); }
        if (!result.success && !QFile::remove(temporaryPath))
            result.error += QStringLiteral(" 未完成的输出文件未能清理。");
    };
    code = voice->SetVoice(found->token.get());
    if (SUCCEEDED(code)) code = voice->SetRate(rate);
    if (SUCCEEDED(code)) code = voice->SetOutput(stream.get(), FALSE);
    const auto speechFlags = SPF_ASYNC | (structured ? SPF_IS_XML | SPF_PARSE_SAPI : SPF_IS_NOT_XML);
    if (SUCCEEDED(code) && !stop()) code = voice->Speak(reinterpret_cast<LPCWSTR>(input.utf16()), speechFlags, nullptr);
    if (FAILED(code)) { result.error = failure(code, QStringLiteral("本机语音生成失败")); finish(); return result; }
    QElapsedTimer timeout; timeout.start();
    while (!stop()) {
        code = voice->WaitUntilDone(20);
        if (FAILED(code)) { result.error = failure(code, QStringLiteral("本机语音生成异常")); break; }
        if (QFileInfo(temporaryPath).size() > maximumSpeechBytes) { result.error = QStringLiteral("本机语音输出超过 64 MiB，任务已停止。"); break; }
        if (timeout.elapsed() > 60000) { result.error = QStringLiteral("本机语音生成超过 60 秒，任务已停止。"); break; }
        try { if (progress) progress(); }
        catch (...) { result.error = QStringLiteral("语音任务进度通知异常，输出未采用。"); break; }
        if (code == S_OK) { result.success = true; break; }
    }
    if (stop()) result.success = false;
    finish();
    if (!result.success) return result;
    media::WaveAudioInfo actual;
    if (!media::probeWaveAudio(temporaryPath, &actual, &result.error)
        || actual.channels != 1 || actual.sampleRate != 16000 || actual.bitsPerSample != 16 || actual.floatingPoint
        || actual.validBitsPerSample || QFileInfo(temporaryPath).size() > maximumSpeechBytes || stop()) {
        result.success = false;
        if (!QFile::remove(temporaryPath)) result.error += QStringLiteral(" 未通过校验的语音输出未能清理。");
        if (result.error.isEmpty() && !result.cancelled) result.error = QStringLiteral("本机语音输出格式未通过校验。");
        return result;
    }
    if (!QFile::copy(temporaryPath, output.absoluteFilePath())) {
        result.success = false; result.error = QStringLiteral("无法发布语音文件，目标可能已存在，既有文件保持不变。"); return result;
    }
    if (stop()) {
        result.success = false;
        if (!QFile::remove(output.absoluteFilePath())) result.error = QStringLiteral("取消后的语音输出未能清理。");
        return result;
    }
    result.voice = selected; result.bytes = QFileInfo(output.absoluteFilePath()).size();
#else
    Q_UNUSED(progress)
    result.error = QStringLiteral("当前本机语音入口仅支持 Windows 系统桌面声音。");
#endif
    return result;
}
} // 命名空间 sceneforge::platform
