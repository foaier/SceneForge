#include "videofixture.h"
#include <algorithm>
#include <memory>
#ifdef Q_OS_WIN
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#endif

bool writeVideoFixture(const QString& path, QString* error)
{
#ifdef Q_OS_WIN
    const auto release = [](auto* p) { if (p) p->Release(); };
    const auto check = [&](HRESULT hr) { if (SUCCEEDED(hr)) return true; *error = QStringLiteral("视频样例失败 0x%1").arg(quint32(hr), 8, 16, QLatin1Char('0')); return false; };
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (!check(com)) return false;
    struct Runtime { ~Runtime() { MFShutdown(); CoUninitialize(); } } runtime;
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
        if (!check(buffer->Unlock()) || !check(buffer->SetCurrentLength(frameBytes))) return false;
        IMFSample* rawSample = nullptr;
        hr = MFCreateSample(&rawSample); std::unique_ptr<IMFSample, decltype(release)> sample(rawSample, release);
        if (!check(hr) || !check(sample->AddBuffer(buffer.get())) || !check(sample->SetSampleTime(LONGLONG(frame) * 400000))
            || !check(sample->SetSampleDuration(400000)) || !check(writer->WriteSample(index, sample.get()))) return false;
    }
    return check(writer->Finalize());
#else
    Q_UNUSED(path)
    *error = QStringLiteral("Windows required"); return false;
#endif
}
