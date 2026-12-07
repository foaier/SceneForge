#include "nativevideoframecopy.h"
#include <cstring>
#include <memory>
#ifdef Q_OS_WIN
#include <mfapi.h>
#include <mferror.h>

namespace sceneforge::platform {
namespace {
template<class T> struct ReleaseCom { void operator()(T* value) const { if (value) value->Release(); } };
template<class T> using ComOwner = std::unique_ptr<T, ReleaseCom<T>>;
bool optionalInteger(IMFMediaType* type, const GUID& key, UINT32 fallback, UINT32* value)
{
    const auto hr = type->GetUINT32(key, value);
    if (hr == MF_E_ATTRIBUTENOTFOUND) { *value = fallback; return true; }
    return SUCCEEDED(hr);
}
}
bool validateNativePreviewType(IMFMediaType* type, QString* error)
{
    UINT32 interlace = 0, transfer = 0, primaries = 0, rotation = 0, numerator = 1, denominator = 1;
    const auto aspect = MFGetAttributeRatio(type, MF_MT_PIXEL_ASPECT_RATIO, &numerator, &denominator);
    if (!optionalInteger(type, MF_MT_INTERLACE_MODE, MFVideoInterlace_Unknown, &interlace)
        || !optionalInteger(type, MF_MT_TRANSFER_FUNCTION, 0, &transfer)
        || !optionalInteger(type, MF_MT_VIDEO_PRIMARIES, 0, &primaries)
        || !optionalInteger(type, MF_MT_VIDEO_ROTATION, 0, &rotation)
        || (aspect != MF_E_ATTRIBUTENOTFOUND && FAILED(aspect)) || !numerator || !denominator) {
        *error = QStringLiteral("画面显示属性损坏，无法可靠预览。"); return false;
    }
    // 当前系统 CPU 预览不提供 HDR 色彩管理、旋转、非方形像素和去隔行保证。
    if ((interlace != MFVideoInterlace_Unknown && interlace != MFVideoInterlace_Progressive && interlace != MFVideoInterlace_MixedInterlaceOrProgressive)
        || transfer > MFVideoTransFunc_709_sym || transfer == MFVideoTransFunc_Log_100 || transfer == MFVideoTransFunc_Log_316
        || primaries > MFVideoPrimaries_SMPTE_C || primaries == MFVideoPrimaries_reserved || rotation != 0 || numerator != denominator) {
        *error = QStringLiteral("当前共同预览支持未旋转、方形像素的逐行 SDR 画面；此文件的显示或色彩属性尚不支持。"); return false;
    }
    return true;
}
bool copyNativeVideoFrame(IMFSample* sample, IMFMediaType* type, QImage* image, QString* error)
{
    UINT32 width = 0, height = 0, strideBits = 0;
    GUID subtype{};
    if (FAILED(type->GetGUID(MF_MT_SUBTYPE, &subtype)) || subtype != MFVideoFormat_RGB32
        || FAILED(MFGetAttributeSize(type, MF_MT_FRAME_SIZE, &width, &height))
        || !width || !height || width > 4096 || height > 4096 || !validateNativePreviewType(type, error)) {
        if (error->isEmpty()) *error = QStringLiteral("系统未提供支持范围内的 RGB 画面。"); return false;
    }
    QRect display(0, 0, int(width), int(height));
    // 解码尺寸可能包含填充行；必须应用展示区域，不能把填充像素作为可见画面。
    for (const auto& key : {MF_MT_MINIMUM_DISPLAY_APERTURE, MF_MT_GEOMETRIC_APERTURE}) {
        MFVideoArea area{}; UINT32 size = 0;
        const auto hr = type->GetBlob(key, reinterpret_cast<UINT8*>(&area), sizeof(area), &size);
        if (hr == MF_E_ATTRIBUTENOTFOUND) continue;
        const QRect candidate(area.OffsetX.value, area.OffsetY.value, area.Area.cx, area.Area.cy);
        if (FAILED(hr) || size != sizeof(area) || area.OffsetX.fract || area.OffsetY.fract
            || candidate.isEmpty() || !QRect(0, 0, int(width), int(height)).contains(candidate)) {
            *error = QStringLiteral("视频显示裁剪区域无效或含未支持的小数像素。"); return false;
        }
        display = candidate; break;
    }
    IMFMediaBuffer* rawBuffer = nullptr;
    auto hr = sample->ConvertToContiguousBuffer(&rawBuffer); ComOwner<IMFMediaBuffer> buffer(rawBuffer);
    if (FAILED(hr)) { *error = QStringLiteral("无法读取视频像素缓冲。"); return false; }
    IMF2DBuffer2* raw2d = nullptr;
    buffer->QueryInterface(IID_IMF2DBuffer2, reinterpret_cast<void**>(&raw2d)); ComOwner<IMF2DBuffer2> surface(raw2d);
    BYTE* scanline = nullptr; BYTE* firstByte = nullptr; DWORD length = 0; LONG pitch = 0;
    if (surface) hr = surface->Lock2DSize(MF2DBuffer_LockFlags_Read, &scanline, &pitch, &firstByte, &length);
    else {
        hr = buffer->Lock(&firstByte, nullptr, &length);
        if (SUCCEEDED(hr)) {
            const auto strideStatus = type->GetUINT32(MF_MT_DEFAULT_STRIDE, &strideBits);
            pitch = strideStatus == MF_E_ATTRIBUTENOTFOUND ? LONG(width * 4) : LONG(strideBits);
            if (FAILED(strideStatus) && strideStatus != MF_E_ATTRIBUTENOTFOUND) pitch = 0;
            const qint64 top = pitch < 0 ? qint64(height - 1) * -qint64(pitch) : 0;
            if (top >= 0 && top < length) scanline = firstByte + top;
        }
    }
    if (FAILED(hr)) { *error = QStringLiteral("无法锁定解码画面。"); return false; }
    struct Unlock {
        IMFMediaBuffer* buffer; IMF2DBuffer2* surface;
        ~Unlock() { if (surface) surface->Unlock2D(); else buffer->Unlock(); }
    } unlock{buffer.get(), surface.get()};
    if (!scanline || qAbs(qint64(pitch)) < qint64(width) * 4) { *error = QStringLiteral("视频像素行跨度无效。"); return false; }
    QImage frame(display.size(), QImage::Format_RGB32);
    if (frame.isNull()) { *error = QStringLiteral("无法分配预览画面。"); return false; }
    const auto base = reinterpret_cast<quintptr>(firstByte), top = reinterpret_cast<quintptr>(scanline);
    if (top < base || top - base >= length) { *error = QStringLiteral("视频首行不在解码缓冲范围内。"); return false; }
    for (int y = 0; y < display.height(); ++y) {
        const qint64 offset = qint64(top - base) + qint64(display.y() + y) * pitch + qint64(display.x()) * 4;
        if (offset < 0 || offset > qint64(length) - qint64(display.width()) * 4) {
            *error = QStringLiteral("视频像素缓冲不完整，预览已停止。"); return false;
        }
        std::memcpy(frame.scanLine(y), firstByte + offset, size_t(display.width()) * 4);
    }
    *image = frame; return true;
}
} // 命名空间 sceneforge::platform
#endif
