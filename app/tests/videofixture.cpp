#include "videofixture.h"
#include <algorithm>
#include <memory>
#include <cstdint>
#ifdef Q_OS_WIN
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#endif

namespace {
bool writeVideo(const QString& path, QString* error, bool rec709, int pattern)
{
#ifdef Q_OS_WIN
    const auto release = [](auto* p) { if (p) p->Release(); };
    const auto check = [&](HRESULT hr) { if (SUCCEEDED(hr)) return true; *error = QStringLiteral("视频样例失败 0x%1").arg(quint32(hr), 8, 16, QLatin1Char('0')); return false; };
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    // Qt's Windows QPA initializes the UI thread as STA.  In that case COM
    // is already usable, but a second MTA request returns RPC_E_CHANGED_MODE.
    // Only undo COM initialization when this fixture owns it.
    if (FAILED(com) && com != RPC_E_CHANGED_MODE) { check(com); return false; }
    const bool ownsCom = SUCCEEDED(com);
    struct Runtime {
        bool ownsCom = false;
        ~Runtime() { MFShutdown(); if (ownsCom) CoUninitialize(); }
    } runtime{ownsCom};
    if (!check(MFStartup(MF_VERSION))) return false;
    IMFSinkWriter* rawWriter = nullptr;
    auto hr = MFCreateSinkWriterFromURL(reinterpret_cast<LPCWSTR>(path.utf16()), nullptr, nullptr, &rawWriter);
    std::unique_ptr<IMFSinkWriter, decltype(release)> writer(rawWriter, release);
    if (!check(hr)) return false;
    constexpr int width = 160, height = 120, frameBytes = width * height * 3 / 2;
    IMFMediaType* rawOutput = nullptr;
    hr = MFCreateMediaType(&rawOutput); std::unique_ptr<IMFMediaType, decltype(release)> output(rawOutput, release);
    if (!check(hr) || !check(output->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video))
        || !check(output->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264))
        || !check(output->SetUINT32(MF_MT_AVG_BITRATE, 200000))
        || !check(output->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive))
        || !check(MFSetAttributeSize(output.get(), MF_MT_FRAME_SIZE, width, height))
        || !check(MFSetAttributeRatio(output.get(), MF_MT_FRAME_RATE, 25, 1))
        || !check(MFSetAttributeRatio(output.get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1))) return false;
    // 只对显式色彩样例写入真实编码元数据，未标注样例继续用于未知色彩拒绝测试。
    if (rec709 && (!check(output->SetUINT32(MF_MT_VIDEO_PRIMARIES, MFVideoPrimaries_BT709))
        || !check(output->SetUINT32(MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_709))
        || !check(output->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709))
        || !check(output->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235)))) return false;
    DWORD index = 0;
    if (!check(writer->AddStream(output.get(), &index))) return false;
    IMFMediaType* rawInput = nullptr;
    hr = MFCreateMediaType(&rawInput); std::unique_ptr<IMFMediaType, decltype(release)> input(rawInput, release);
    if (!check(hr) || !check(output->CopyAllItems(input.get())) || !check(input->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12))
        || !check(writer->SetInputMediaType(index, input.get(), nullptr)) || !check(writer->BeginWriting())) return false;
    for (int frame = 0; frame < 25; ++frame) {
        IMFMediaBuffer* rawBuffer = nullptr;
        hr = MFCreateMemoryBuffer(frameBytes, &rawBuffer); std::unique_ptr<IMFMediaBuffer, decltype(release)> buffer(rawBuffer, release);
        if (!check(hr)) return false;
        BYTE* bytes = nullptr;
        if (!check(buffer->Lock(&bytes, nullptr, nullptr))) return false;
        std::fill_n(bytes, width * height, BYTE(16 + frame));
        std::fill_n(bytes + width * height, width * height / 2, BYTE(128));
        if (pattern > 0) {
            for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x)
                bytes[y * width + x] = BYTE((x / 20 + pattern + frame / 4) % 4 == 0 ? 220 : 60 + pattern * 20 + y / 4);
            for (int offset = width * height; offset < frameBytes; offset += 2) {
                bytes[offset] = BYTE(80 + pattern * 13); bytes[offset + 1] = BYTE(168 - pattern * 10);
            }
        }
        if (pattern == 6 || pattern == 7) {
            const auto texture = [](int x, int y, int salt) {
                std::uint32_t v = std::uint32_t(x / 3 + 719 * (y / 3) + salt);
                v = (v ^ (v >> 16)) * 0x45d9f3bU; v = (v ^ (v >> 16)) * 0x45d9f3bU;
                return int((v ^ (v >> 16)) % 180) + 45;
            };
            for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
                int value = 16;
                if (frame < 23) {
                    if (pattern == 6) value = texture(x-frame+100,y-frame/3+100,73);
                    else {
                        const int localX=x-(26+frame*2),localY=y-(35+frame/2);
                        value = localX>=0 && localX<32 && localY>=0 && localY<24 ? texture(localX,localY,983) : texture(x,y,127)/6;
                    }
                }
                bytes[y*width+x] = BYTE(value);
            }
            std::fill_n(bytes+width*height,width*height/2,BYTE(128));
        }
        if (!check(buffer->Unlock()) || !check(buffer->SetCurrentLength(frameBytes))) return false;
        IMFSample* rawSample = nullptr;
        hr = MFCreateSample(&rawSample); std::unique_ptr<IMFSample, decltype(release)> sample(rawSample, release);
        if (!check(hr) || !check(sample->AddBuffer(buffer.get())) || !check(sample->SetSampleTime(LONGLONG(frame) * 400000))
            || !check(sample->SetSampleDuration(400000)) || !check(writer->WriteSample(index, sample.get()))) return false;
    }
    return check(writer->Finalize());
#else
    Q_UNUSED(path)
    Q_UNUSED(rec709)
    Q_UNUSED(pattern)
    *error = QStringLiteral("Windows required"); return false;
#endif
}
} // 匿名命名空间
bool writeVideoFixture(const QString& path, QString* error, bool rec709)
{ return writeVideo(path, error, rec709, 0); }
bool writePatternVideoFixture(const QString& path, QString* error, int pattern)
{
    if (pattern < 1 || pattern > 5) { if (error) *error = QStringLiteral("测试机位图案须为 1–5。"); return false; }
    return writeVideo(path, error, true, pattern);
}
bool writeMotionVideoFixture(const QString& path, QString* error, bool region)
{ return writeVideo(path,error,true,region ? 7 : 6); }
