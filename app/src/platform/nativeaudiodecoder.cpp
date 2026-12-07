#include "nativeaudiodecoder.h"
#include <QDataStream>
#include <QFileInfo>
#include <QSaveFile>
#include <memory>

#ifdef Q_OS_WIN
#include <windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#endif

namespace sceneforge::platform {
namespace {
constexpr qint64 maximumBytes = 512LL * 1024 * 1024;
QByteArray waveHeader(int channels, int rate, quint32 dataBytes)
{
    QByteArray bytes;
    QDataStream stream(&bytes, QIODevice::WriteOnly); stream.setByteOrder(QDataStream::LittleEndian);
    stream.writeRawData("RIFF", 4); stream << quint32(dataBytes + 36);
    stream.writeRawData("WAVEfmt ", 8); stream << quint32(16) << quint16(1) << quint16(channels);
    stream << quint32(rate) << quint32(rate * channels * 2) << quint16(channels * 2) << quint16(16);
    stream.writeRawData("data", 4); stream << dataBytes;
    return bytes;
}
#ifdef Q_OS_WIN
template<class T> struct ReleaseCom { void operator()(T* object) const { if (object) object->Release(); } };
template<class T> using ComOwner = std::unique_ptr<T, ReleaseCom<T>>;
// 启动对象先构造、最后析构，确保所有 COM 对象先于 MFShutdown 释放。
struct MediaRuntime {
    HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    HRESULT media = SUCCEEDED(com) ? MFStartup(MF_VERSION, MFSTARTUP_FULL) : com;
    ~MediaRuntime() { if (SUCCEEDED(media)) MFShutdown(); if (SUCCEEDED(com)) CoUninitialize(); }
};
#endif
}

NativeAudioDecodeResult decodeNativeAudio(const QString& source, const QString& destination,
    const std::atomic_bool& cancelled, const std::function<void(qint64)>& progress)
{
    NativeAudioDecodeResult result;
    const auto stop = [&] { result.cancelled = cancelled.load(); return result.cancelled; };
    if (stop()) return result;
    const QFileInfo input(source), outputInfo(destination);
    if (!input.isFile() || input.isSymLink() || input.size() <= 0 || input.size() > maximumBytes
        || outputInfo.exists() || outputInfo.isSymLink() || !QFileInfo(outputInfo.absolutePath()).isDir()) {
        result.error = QStringLiteral("请选择不超过 512 MiB 的本机音频文件和不存在的输出文件。"); return result;
    }
#ifdef Q_OS_WIN
    const auto failed = [&](HRESULT code, const QString& operation) {
        if (SUCCEEDED(code)) return false;
        result.error = operation + QStringLiteral("（系统错误 0x%1）。").arg(quint32(code), 8, 16, QLatin1Char('0'));
        return true;
    };
    MediaRuntime runtime;
    if (failed(runtime.media, QStringLiteral("Windows 音频解码组件不可用"))) return result;
    IMFByteStream* streamRaw = nullptr;
    // 通过文件流打开，输入不能被当作网络 URL 解析。
    auto code = MFCreateFile(MF_ACCESSMODE_READ, MF_OPENMODE_FAIL_IF_NOT_EXIST, MF_FILEFLAGS_NONE,
        reinterpret_cast<LPCWSTR>(input.absoluteFilePath().utf16()), &streamRaw);
    ComOwner<IMFByteStream> stream(streamRaw);
    if (failed(code, QStringLiteral("无法打开本机音频原件"))) return result;
    IMFSourceReader* readerRaw = nullptr;
    code = MFCreateSourceReaderFromByteStream(stream.get(), nullptr, &readerRaw);
    ComOwner<IMFSourceReader> reader(readerRaw);
    if (failed(code, QStringLiteral("系统无法识别此音频容器或编码"))) return result;
    if (stop()) return result;
    int audioStreams = 0;
    for (DWORD index = 0; index < 64; ++index) {
        IMFMediaType* nativeRaw = nullptr;
        code = reader->GetNativeMediaType(index, 0, &nativeRaw); ComOwner<IMFMediaType> native(nativeRaw);
        if (code == MF_E_INVALIDSTREAMNUMBER) break;
        if (failed(code, QStringLiteral("无法检查文件中的媒体流"))) return result;
        GUID major{}, subtype{};
        if (failed(native->GetGUID(MF_MT_MAJOR_TYPE, &major), QStringLiteral("无法识别媒体流类型"))) return result;
        if (major != MFMediaType_Audio || ++audioStreams > 1) {
            result.error = QStringLiteral("当前录音入口仅支持单音轨文件，请先分离视频或其他音轨。"); return result;
        }
        if (failed(native->GetGUID(MF_MT_SUBTYPE, &subtype), QStringLiteral("无法识别音频编码"))) return result;
        const auto extension = input.suffix().toLower();
        const bool supported = (extension == "wav" && subtype == MFAudioFormat_PCM)
            || (extension == "mp3" && subtype == MFAudioFormat_MP3)
            || ((extension == "m4a" || extension == "aac") && (subtype == MFAudioFormat_AAC || subtype == MFAudioFormat_ADTS));
        if (!supported) { result.error = QStringLiteral("音频编码与扩展名不一致，或超出已验证范围。"); return result; }
    }
    if (audioStreams != 1) { result.error = QStringLiteral("文件没有唯一的可读取音轨。"); return result; }
    if (failed(reader->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS, FALSE), QStringLiteral("无法选择音频流"))
        || failed(reader->SetStreamSelection(MF_SOURCE_READER_FIRST_AUDIO_STREAM, TRUE), QStringLiteral("文件没有可读取的音频流"))) return result;
    IMFMediaType* requestedRaw = nullptr;
    code = MFCreateMediaType(&requestedRaw); ComOwner<IMFMediaType> requested(requestedRaw);
    if (failed(code, QStringLiteral("无法创建音频格式"))) return result;
    if (failed(requested->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio), QStringLiteral("无法指定音频类型"))
        || failed(requested->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM), QStringLiteral("无法指定 PCM 输出"))
        || failed(requested->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16), QStringLiteral("无法指定 16 位采样"))
        || failed(reader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, nullptr, requested.get()), QStringLiteral("此音频无法解码为 16 位 PCM"))) return result;
    IMFMediaType* currentRaw = nullptr;
    code = reader->GetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, &currentRaw);
    ComOwner<IMFMediaType> current(currentRaw);
    if (failed(code, QStringLiteral("无法读取解码格式"))) return result;
    UINT32 channels = 0, rate = 0, bits = 0, alignment = 0;
    GUID subtype{};
    if (failed(current->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &channels), QStringLiteral("缺少声道信息"))
        || failed(current->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate), QStringLiteral("缺少采样率信息"))
        || failed(current->GetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, &bits), QStringLiteral("缺少采样位深信息"))
        || failed(current->GetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, &alignment), QStringLiteral("缺少采样对齐信息"))
        || failed(current->GetGUID(MF_MT_SUBTYPE, &subtype), QStringLiteral("缺少音频类型"))) return result;
    if (subtype != MFAudioFormat_PCM || bits != 16 || (channels != 1 && channels != 2) || rate < 8000 || rate > 96000 || alignment != channels * 2) {
        result.error = QStringLiteral("解码结果超出单／双声道、8–96 kHz、16 位 PCM 范围。"); return result;
    }
    QSaveFile output(destination);
    if (!output.open(QIODevice::WriteOnly) || output.write(waveHeader(int(channels), int(rate), 0)) != 44) {
        result.error = QStringLiteral("无法创建音频解码副本。"); return result;
    }
    qint64 count = 0; int emptySamples = 0;
    while (true) {
        if (stop()) return result;
        DWORD flags = 0; LONGLONG timestamp = 0; IMFSample* sampleRaw = nullptr;
        code = reader->ReadSample(MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, nullptr, &flags, &timestamp, &sampleRaw);
        ComOwner<IMFSample> sample(sampleRaw);
        if (failed(code, QStringLiteral("音频解码失败"))) return result;
        if (stop()) return result;
        if (flags & (MF_SOURCE_READERF_ERROR | MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED | MF_SOURCE_READERF_NATIVEMEDIATYPECHANGED | MF_SOURCE_READERF_STREAMTICK)) {
            result.error = QStringLiteral("音频存在解码错误、格式切换或时间间隙，未输出不确定结果。"); return result;
        }
        if (sample) {
            IMFMediaBuffer* bufferRaw = nullptr;
            code = sample->ConvertToContiguousBuffer(&bufferRaw); ComOwner<IMFMediaBuffer> buffer(bufferRaw);
            if (failed(code, QStringLiteral("无法读取解码采样"))) return result;
            BYTE* data = nullptr; DWORD size = 0;
            if (failed(buffer->Lock(&data, nullptr, &size), QStringLiteral("无法访问解码缓冲区"))) return result;
            const bool valid = size > 0 && size % alignment == 0 && count + size <= maximumBytes - 44;
            const bool written = valid && output.write(reinterpret_cast<const char*>(data), size) == size;
            code = buffer->Unlock();
            if (!written || failed(code, QStringLiteral("无法释放解码缓冲区"))) {
                if (result.error.isEmpty()) result.error = QStringLiteral("解码数据不完整、超过 512 MiB 或写入失败。"); return result;
            }
            count += size; emptySamples = 0;
            try { if (progress) progress(count); }
            catch (...) { result.error = QStringLiteral("解码进度通知失败，结果未保存。"); return result; }
        } else if (++emptySamples > 100) {
            result.error = QStringLiteral("音频解码连续返回空采样，已停止。"); return result;
        }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
    }
    if (stop()) return result;
    if (!count || QFileInfo::exists(destination) || !output.seek(0)
        || output.write(waveHeader(int(channels), int(rate), quint32(count))) != 44 || !output.commit()) {
        result.error = QStringLiteral("音频为空、目标已存在或无法保存完整解码副本。"); return result;
    }
    result.format = {int(channels), int(rate), 16, int(alignment), count / alignment, 44, count};
    result.success = true;
#else
    Q_UNUSED(progress)
    result.error = QStringLiteral("当前系统尚未配置此音频解码后端。");
#endif
    return result;
}
}
