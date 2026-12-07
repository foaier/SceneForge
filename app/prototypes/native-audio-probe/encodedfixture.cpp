#include "encodedfixture.h"
#include <algorithm>
#include <memory>
#ifdef Q_OS_WIN
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#endif

bool writeEncodedSilence(const QString& path, bool mp3, QString* error)
{
#ifdef Q_OS_WIN
    const auto release = [](auto* object) { if (object) object->Release(); };
    const auto check = [&](HRESULT hr) { if (SUCCEEDED(hr)) return true; *error = QStringLiteral("0x%1").arg(quint32(hr), 8, 16, QLatin1Char('0')); return false; };
    // 调用方已初始化测试线程中的 COM 和 Media Foundation。
    IMFSinkWriter* rawWriter = nullptr;
    auto code = MFCreateSinkWriterFromURL(reinterpret_cast<LPCWSTR>(path.utf16()), nullptr, nullptr, &rawWriter);
    std::unique_ptr<IMFSinkWriter, decltype(release)> writer(rawWriter, release);
    if (!check(code)) return false;
    IMFMediaType* rawOutput = nullptr;
    code = MFCreateMediaType(&rawOutput); std::unique_ptr<IMFMediaType, decltype(release)> output(rawOutput, release);
    if (!check(code) || !check(output->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio))
        || !check(output->SetGUID(MF_MT_SUBTYPE, mp3 ? MFAudioFormat_MP3 : MFAudioFormat_AAC))
        || !check(output->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2)) || !check(output->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, 48000))
        || !check(output->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16)) || !check(output->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 16000))
        || !check(output->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 1))) return false;
    DWORD index = 0;
    if (!check(writer->AddStream(output.get(), &index))) return false;
    IMFMediaType* rawInput = nullptr;
    code = MFCreateMediaType(&rawInput); std::unique_ptr<IMFMediaType, decltype(release)> input(rawInput, release);
    if (!check(code) || !check(input->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio)) || !check(input->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM))
        || !check(input->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2)) || !check(input->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, 48000))
        || !check(input->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16)) || !check(input->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 4))
        || !check(input->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 192000)) || !check(writer->SetInputMediaType(index, input.get(), nullptr))
        || !check(writer->BeginWriting())) return false;
    for (int i = 0; i < 10; ++i) {
        IMFMediaBuffer* rawBuffer = nullptr;
        code = MFCreateMemoryBuffer(19200, &rawBuffer); std::unique_ptr<IMFMediaBuffer, decltype(release)> buffer(rawBuffer, release);
        if (!check(code)) return false;
        BYTE* data = nullptr;
        if (!check(buffer->Lock(&data, nullptr, nullptr))) return false;
        std::fill_n(data, 19200, BYTE{});
        if (!check(buffer->Unlock()) || !check(buffer->SetCurrentLength(19200))) return false;
        IMFSample* rawSample = nullptr;
        code = MFCreateSample(&rawSample); std::unique_ptr<IMFSample, decltype(release)> sample(rawSample, release);
        if (!check(code) || !check(sample->AddBuffer(buffer.get())) || !check(sample->SetSampleTime(LONGLONG(i) * 1000000))
            || !check(sample->SetSampleDuration(1000000)) || !check(writer->WriteSample(index, sample.get()))) return false;
    }
    return check(writer->Finalize());
#else
    Q_UNUSED(path) Q_UNUSED(mp3)
    *error = QStringLiteral("Windows required"); return false;
#endif
}
