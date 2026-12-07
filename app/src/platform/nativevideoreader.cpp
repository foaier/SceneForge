#include "nativevideoreader.h"
#include "nativevideoframecopy.h"
#include <QElapsedTimer>
#include <QFileInfo>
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
#ifdef Q_OS_WIN
template<class T> struct ReleaseCom { void operator()(T* object) const { if (object) object->Release(); } };
template<class T> using ComOwner = std::unique_ptr<T, ReleaseCom<T>>;
struct MediaRuntime {
    HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    HRESULT media = SUCCEEDED(com) ? MFStartup(MF_VERSION) : com;
    ~MediaRuntime() { if (SUCCEEDED(media)) MFShutdown(); if (SUCCEEDED(com)) CoUninitialize(); }
};
#endif
}
NativeVideoTiming readNativeVideo(const QString& path, const std::atomic_bool& cancelled,
    qint64 firstTicks, qint64 endTicks, const NativeVideoFrameConsumer& consumer, const std::function<void()>& progress)
{
    NativeVideoTiming result;
    const auto stop = [&] { result.cancelled = cancelled.load(); return result.cancelled; };
    if (stop()) return result;
    const QFileInfo file(path);
    if (!file.isFile() || file.isSymLink() || file.size() <= 0 || file.size() > 2LL * 1024 * 1024 * 1024
        || !QStringList{"mp4", "mov", "m4v"}.contains(file.suffix().toLower())) {
        result.error = QStringLiteral("本次画面检查支持不超过 2 GiB 的本机 MP4／MOV／M4V 文件。"); return result;
    }
#ifdef Q_OS_WIN
    const auto failed = [&](HRESULT hr, const QString& operation) {
        if (SUCCEEDED(hr)) return false;
        result.error = operation + QStringLiteral("（系统错误 0x%1）。").arg(quint32(hr), 8, 16, QLatin1Char('0')); return true;
    };
    MediaRuntime runtime;
    if (failed(runtime.media, QStringLiteral("Windows 视频读取组件不可用"))) return result;
    IMFByteStream* rawStream = nullptr;
    auto hr = MFCreateFile(MF_ACCESSMODE_READ, MF_OPENMODE_FAIL_IF_NOT_EXIST, MF_FILEFLAGS_NONE,
        reinterpret_cast<LPCWSTR>(file.absoluteFilePath().utf16()), &rawStream);
    ComOwner<IMFByteStream> stream(rawStream);
    if (failed(hr, QStringLiteral("无法打开本机视频"))) return result;
    IMFAttributes* rawAttributes = nullptr;
    hr = MFCreateAttributes(&rawAttributes, 2); ComOwner<IMFAttributes> attributes(rawAttributes);
    if (failed(hr, QStringLiteral("无法建立视频读取参数"))) return result;
    if (consumer && failed(attributes->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE), QStringLiteral("系统画面转换不可用"))) return result;
    IMFSourceReader* rawReader = nullptr;
    hr = MFCreateSourceReaderFromByteStream(stream.get(), attributes.get(), &rawReader);
    ComOwner<IMFSourceReader> reader(rawReader);
    if (failed(hr, QStringLiteral("系统无法识别该视频容器或编码")) || stop()) return result;
    DWORD videoIndex = MF_SOURCE_READER_INVALID_STREAM_INDEX;
    bool reachedEnd = false;
    for (DWORD index = 0; index < 64; ++index) {
        if (stop()) return result;
        IMFMediaType* rawType = nullptr;
        hr = reader->GetNativeMediaType(index, 0, &rawType); ComOwner<IMFMediaType> type(rawType);
        if (hr == MF_E_INVALIDSTREAMNUMBER) { reachedEnd = true; break; }
        if (failed(hr, QStringLiteral("无法枚举视频轨道"))) return result;
        GUID major{};
        if (failed(type->GetGUID(MF_MT_MAJOR_TYPE, &major), QStringLiteral("无法识别轨道类型"))) return result;
        if (major != MFMediaType_Video) continue;
        if (videoIndex != MF_SOURCE_READER_INVALID_STREAM_INDEX) { result.error = QStringLiteral("文件含多个视频轨道，请先明确要检查的画面。"); return result; }
        if (consumer && !validateNativePreviewType(type.get(), &result.error)) return result;
        videoIndex = index;
    }
    if (!reachedEnd || videoIndex == MF_SOURCE_READER_INVALID_STREAM_INDEX) {
        result.error = QStringLiteral("文件没有唯一视频轨道，或轨道数量超出检查范围。"); return result;
    }
    if (failed(reader->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS, FALSE), QStringLiteral("无法关闭其他轨道"))
        || failed(reader->SetStreamSelection(videoIndex, TRUE), QStringLiteral("无法选择视频轨道"))) return result;
    IMFMediaType* rawRequested = nullptr;
    hr = MFCreateMediaType(&rawRequested); ComOwner<IMFMediaType> requested(rawRequested);
    if (failed(hr, QStringLiteral("无法建立视频解码格式"))
        || failed(requested->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video), QStringLiteral("无法指定视频类型"))
        || failed(requested->SetGUID(MF_MT_SUBTYPE, consumer ? MFVideoFormat_RGB32 : MFVideoFormat_NV12), QStringLiteral("无法指定解码样本格式"))
        || failed(reader->SetCurrentMediaType(videoIndex, nullptr, requested.get()), QStringLiteral("系统无法将该视频解码为检查所需的样本"))) return result;
    IMFMediaType* rawCurrent = nullptr;
    hr = reader->GetCurrentMediaType(videoIndex, &rawCurrent); ComOwner<IMFMediaType> current(rawCurrent);
    if (failed(hr, QStringLiteral("无法读取解码画面信息"))) return result;
    UINT32 width = 0, height = 0;
    if (failed(MFGetAttributeSize(current.get(), MF_MT_FRAME_SIZE, &width, &height), QStringLiteral("视频没有画面尺寸"))) return result;
    if (width == 0 || height == 0 || width > 4096 || height > 4096) { result.error = QStringLiteral("当前画面检查的宽高范围为 1–4096 像素。"); return result; }
    result.width = int(width); result.height = int(height);
    int emptySamples = 0;
    qint64 previousStart = -1;
    constexpr qint64 maximumTicks = 24LL * 60 * 60 * 10000000;
    QElapsedTimer notifications; notifications.start();
    while (true) {
        if (stop()) return result;
        IMFSample* rawSample = nullptr; DWORD flags = 0; LONGLONG timestamp = 0;
        hr = reader->ReadSample(videoIndex, 0, nullptr, &flags, &timestamp, &rawSample);
        ComOwner<IMFSample> sample(rawSample);
        if (failed(hr, QStringLiteral("视频样本读取失败")) || stop()) return result;
        if ((flags & MF_SOURCE_READERF_ERROR) || (result.frameCount > 0
            && (flags & (MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED | MF_SOURCE_READERF_NATIVEMEDIATYPECHANGED)))) {
            result.error = QStringLiteral("视频解码出错或中途格式变化，无法完成可靠的时间检查。"); return result;
        }
        // 系统解码器可在输出首帧时完成格式协商；必须重新核对，不能将真正的中途变化吞掉。
        if (flags & (MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED | MF_SOURCE_READERF_NATIVEMEDIATYPECHANGED)) {
            IMFMediaType* rawUpdated = nullptr;
            hr = reader->GetCurrentMediaType(videoIndex, &rawUpdated); ComOwner<IMFMediaType> updated(rawUpdated);
            GUID subtype{};
            if (failed(hr, QStringLiteral("无法核对首帧格式"))
                || failed(updated->GetGUID(MF_MT_SUBTYPE, &subtype), QStringLiteral("首帧缺少采样类型"))
                || failed(MFGetAttributeSize(updated.get(), MF_MT_FRAME_SIZE, &width, &height), QStringLiteral("首帧缺少尺寸"))) return result;
            if (subtype != (consumer ? MFVideoFormat_RGB32 : MFVideoFormat_NV12) || !width || !height || width > 4096 || height > 4096) {
                result.error = QStringLiteral("首帧解码格式超出检查范围。"); return result;
            }
            result.width = int(width); result.height = int(height); current = std::move(updated);
        }
        if (flags & MF_SOURCE_READERF_STREAMTICK) ++result.gapCount;
        if (sample) {
            UINT32 interlaced = 0, scanMode = 0;
            const auto scanResult = sample->GetUINT32(MFSampleExtension_Interlaced, &interlaced);
            const auto modeResult = current->GetUINT32(MF_MT_INTERLACE_MODE, &scanMode);
            if (SUCCEEDED(scanResult) && interlaced) ++result.interlacedFrames;
            else if (FAILED(scanResult) && (FAILED(modeResult) || scanMode != MFVideoInterlace_Progressive)) ++result.unknownScanFrames;
            if (consumer && (result.interlacedFrames || result.unknownScanFrames)) {
                result.error = QStringLiteral("视频包含隔行帧或无法确认逐行属性的帧，当前共同预览不对其进行自动去隔行。"); return result;
            }
            LONGLONG duration = 0; DWORD bytes = 0;
            if (failed(sample->GetSampleDuration(&duration), QStringLiteral("视频帧缺少持续时间"))
                || failed(sample->GetTotalLength(&bytes), QStringLiteral("无法读取视频帧大小"))) return result;
            if (timestamp < 0 || duration <= 0 || timestamp > maximumTicks || duration > maximumTicks - timestamp
                || timestamp <= previousStart || bytes < (consumer ? quint64(width) * height * 4 : quint64(width) * height * 3 / 2) || ++result.frameCount > 300000) {
                result.error = QStringLiteral("视频时间戳、解码帧或帧数超出可靠检查范围；未采用不完整结果。"); return result;
            }
            // 允许系统时间基换算造成的 1 个 tick 舍入，其他间隙或重叠单独报告。
            if (result.frameCount > 1 && qAbs(timestamp - result.endTicks) > 1) ++result.gapCount;
            if (result.frameCount == 1) result.firstTicks = timestamp;
            result.endTicks = timestamp + duration; previousStart = timestamp; emptySamples = 0;
            const auto relativeStart = timestamp - result.firstTicks, relativeEnd = relativeStart + duration;
            if (consumer && relativeStart < endTicks && relativeEnd > firstTicks) {
                QImage image;
                if (!copyNativeVideoFrame(sample.get(), current.get(), &image, &result.error)) return result;
                try {
                    if (!consumer(image, relativeStart, relativeEnd)) {
                        result.error = QStringLiteral("无法保留本次画面预览，准备已停止。"); return result;
                    }
                } catch (...) { result.error = QStringLiteral("画面接收器发生异常，准备已停止。"); return result; }
            }
            if (progress && notifications.elapsed() >= 500) { progress(); notifications.restart(); }
        } else if (!(flags & MF_SOURCE_READERF_ENDOFSTREAM) && ++emptySamples > 100) {
            result.error = QStringLiteral("视频连续返回空样本，检查已停止。"); return result;
        }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
    }
    if (stop()) return result;
    if (result.frameCount == 0) { result.error = QStringLiteral("文件没有可解码的视频帧。"); return result; }
    result.success = true;
#else
    Q_UNUSED(firstTicks)
    Q_UNUSED(endTicks)
    Q_UNUSED(consumer)
    Q_UNUSED(progress)
    result.error = QStringLiteral("当前系统尚未接入视频时间检查后端。");
#endif
    return result;
}
} // 命名空间 sceneforge::platform
