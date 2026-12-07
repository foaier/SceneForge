#include "../src/platform/nativevideoframes.h"
#include "../src/platform/nativevideoframecopy.h"
#include "../src/platform/pcmaudiostream.h"
#include "videofixture.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QTemporaryDir>
#include <algorithm>
#include <cstring>
#include <iostream>
#include <stdexcept>
#ifdef Q_OS_WIN
#include <mfapi.h>
#endif

using namespace sceneforge;
namespace {
void require(bool ok, const QString& message) { if (!ok) throw std::runtime_error(message.toStdString()); }
void frames(const QString& root)
{
    QString error; const auto video = root + "/原创画面.mp4";
    require(writeVideoFixture(video, &error), error);
    std::atomic_bool cancelled(false); QList<QImage> pictures; QList<qint64> times;
    auto result = platform::readNativeVideoFrames(video, 2000000, 6000000, cancelled, [&](const QImage& image, qint64 start, qint64 end) {
        require(start >= 2000000 && end <= 6000000 && end - start == 400000, "frame interval");
        pictures.append(image); times.append(start); return true;
    });
    require(result.success && result.frameCount == 25 && pictures.size() == 10, result.error);
    require(pictures.first().size() == QSize(160, 120), QStringLiteral("padded/cropped display incorrect %1x%2").arg(pictures.first().width()).arg(pictures.first().height()));
    require(qRed(pictures.last().pixel(80, 60)) > qRed(pictures.first().pixel(80, 60)), "frames did not contain changing decoded pixels");
    result = platform::readNativeVideoFrames(video, 11000000, 12000000, cancelled, [](const QImage&, qint64, qint64) { throw std::runtime_error("outside range callback"); return false; });
    require(result.success, result.error);
    result = platform::readNativeVideoFrames(video, 0, 10000000, cancelled, [&](const QImage&, qint64, qint64) { cancelled.store(true); return true; });
    require(!result.success && result.cancelled, "decoder did not cancel"); cancelled.store(false);
    result = platform::readNativeVideoFrames(video, 0, 10000000, cancelled, [](const QImage&, qint64, qint64) { return false; });
    require(!result.success && !result.error.isEmpty(), "consumer failure swallowed");
    result = platform::readNativeVideoFrames(video, 0, 10000000, cancelled, [](const QImage&, qint64, qint64) -> bool { throw std::runtime_error("stop"); });
    require(!result.success && !result.error.isEmpty(), "consumer exception escaped");
    require(!platform::readNativeVideoFrames(video, 0, 0, cancelled, {}).success, "invalid range accepted");
    std::cout << "PASS real decoded changing pixels, display crop, exact selection, cancellation and consumer failure\n";
}
void displayRules()
{
#ifdef Q_OS_WIN
    IMFMediaType* type = nullptr; require(SUCCEEDED(MFCreateMediaType(&type)), "create type"); QString error;
    require(platform::validateNativePreviewType(type, &error), error);
    type->SetUINT32(MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_2084);
    require(!platform::validateNativePreviewType(type, &error), "PQ silently rendered as SDR");
    type->SetUINT32(MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_HLG);
    require(!platform::validateNativePreviewType(type, &error), "HLG silently rendered as SDR");
    type->SetUINT32(MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_Log_100);
    require(!platform::validateNativePreviewType(type, &error), "log silently rendered as SDR");
    type->SetUINT32(MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_709); type->SetUINT32(MF_MT_VIDEO_ROTATION, 90);
    require(!platform::validateNativePreviewType(type, &error), "rotation ignored"); type->SetUINT32(MF_MT_VIDEO_ROTATION, 0);
    MFSetAttributeRatio(type, MF_MT_PIXEL_ASPECT_RATIO, 2, 1);
    require(!platform::validateNativePreviewType(type, &error), "non-square pixels distorted"); MFSetAttributeRatio(type, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
    type->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_FieldInterleavedUpperFirst);
    require(!platform::validateNativePreviewType(type, &error), "interlace ignored");
    type->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video); type->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
    MFSetAttributeSize(type, MF_MT_FRAME_SIZE, 2, 3); type->SetUINT32(MF_MT_DEFAULT_STRIDE, UINT32(-12));
    MFVideoArea area{}; area.OffsetY.value = 1; area.Area.cx = 2; area.Area.cy = 2;
    type->SetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE, reinterpret_cast<const UINT8*>(&area), sizeof(area));
    IMFMediaBuffer* buffer = nullptr; IMFSample* sample = nullptr;
    require(SUCCEEDED(MFCreateMemoryBuffer(36, &buffer)) && SUCCEEDED(MFCreateSample(&sample)), "create pixel fixture");
    BYTE* bytes = nullptr; require(SUCCEEDED(buffer->Lock(&bytes, nullptr, nullptr)), "lock pixel fixture");
    const QRgb colors[]{qRgb(0, 0, 255), qRgb(0, 255, 0), qRgb(255, 0, 0)};
    for (int y = 0; y < 3; ++y) for (int x = 0; x < 2; ++x) std::memcpy(bytes + y * 12 + x * 4, &colors[y], 4);
    buffer->Unlock(); buffer->SetCurrentLength(36); sample->AddBuffer(buffer);
    QImage image; error.clear();
    require(platform::copyNativeVideoFrame(sample, type, &image, &error) && image.size() == QSize(2, 2)
        && image.pixel(0, 0) == qRgb(0, 255, 0) && image.pixel(1, 1) == qRgb(0, 0, 255), "bottom-up stride/crop: " + error);
    buffer->SetCurrentLength(7); error.clear();
    require(!platform::copyNativeVideoFrame(sample, type, &image, &error), "truncated pixel buffer accepted");
    sample->Release(); buffer->Release(); type->Release();
#endif
    std::cout << "PASS explicit unsupported HDR/log/rotation/aspect/interlace rejection, negative padded stride/crop and truncated pixels\n";
}
void playbackClock()
{
    media::WaveAudioInfo format; format.channels = 1; format.sampleRate = 16000; format.bitsPerSample = 16; format.frameBytes = 2;
    std::atomic_bool cancelled(false); QList<qint64> positions;
    auto zeroes = [](char* data, qint64 size) { std::fill_n(data, size, char{}); return size; };
    auto result = platform::streamPcmAudio(format, 12800, zeroes, cancelled, {}, [&](qint64 frame) { positions.append(frame); return true; });
    require(result.success && positions.size() > 3 && positions.first() < positions.last() && result.playedFrames >= 12000, result.error);
    for (int i = 1; i < positions.size(); ++i) require(positions[i] >= positions[i - 1] && positions[i] <= 12800, "device clock out of range");
    result = platform::streamPcmAudio(format, 12800, zeroes, cancelled, {}, [](qint64) { return false; });
    require(!result.success && !result.cleanupFailed, "frame presentation failure ignored/device leaked");
    result = platform::streamPcmAudio(format, 1600, zeroes, cancelled, {}, [](qint64) -> bool { throw std::runtime_error("presentation failure"); });
    require(!result.success && !result.cleanupFailed, "clock exception escaped");
    result = platform::streamPcmAudio(format, 1600, zeroes, cancelled);
    require(result.success, "device failed after callback failure: " + result.error);
    for (const int invalid : {0, 21, -1}) {
        bool read = false;
        result = platform::streamPcmAudio(format, 1600, [&](char*, qint64 size) { read = true; return size; },
                                          cancelled, {}, {}, nullptr, invalid);
        require(!result.success && !read && !result.error.isEmpty(), "invalid clock polling interval opened/read audio");
    }
    positions.clear();
    result = platform::streamPcmAudio(format, 6400, zeroes, cancelled, {}, [&](qint64 frame) {
        positions.append(frame); return true;
    }, nullptr, 4);
    require(result.success && result.submittedBytes == 12800 && positions.size() > 3, "short clock polling failed: " + result.error);
    for (int i = 1; i < positions.size(); ++i)
        require(positions[i] >= positions[i - 1] && positions[i] <= 6400, "short polling clock out of range");
    std::cout << "PASS actual silent device position, monotonic bounded clock, presentation failure cleanup and restart\n";
}
void pauseClock()
{
    media::WaveAudioInfo format; format.channels = 2; format.sampleRate = 48000; format.bitsPerSample = 16; format.frameBytes = 4;
    std::atomic_bool cancelled(false), paused(true);
    int reads = 0, frozenCallbacks = 0, resumeCallbacks = 0;
    qint64 last = 0;
    QElapsedTimer frozen; frozen.start();
    const auto reader = [&](char* bytes, qint64 size) { ++reads; std::fill_n(bytes, size, char{}); return size; };
    auto result = platform::streamPcmAudio(format, 48000, reader, cancelled, {}, [&](qint64 position) {
        require(position >= last, "pause clock moved backwards"); last = position;
        if (paused.load()) {
            ++frozenCallbacks;
            require(position == 0 && reads == 4, "initial pause played/refilled queued samples");
            // 超过设备停滞阈值再恢复，验证用户主动暂停不会被十秒看门狗当作设备故障。
            if (frozen.elapsed() >= 10150) paused = false;
        } else ++resumeCallbacks;
        return true;
    }, &paused);
    require(result.success && !result.cleanupFailed && frozenCallbacks >= 4 && resumeCallbacks > 3
        && result.playedFrames >= 47000 && result.submittedBytes == 192000 && reads == 5, "pause/resume lost or repeated samples: " + result.error);
    cancelled = false; paused = false;
    bool requested = false; qint64 pausePosition = -1; int stable = 0;
    result = platform::streamPcmAudio(format, 96000, reader, cancelled, {}, [&](qint64 position) {
        if (!requested && position >= 4800) { paused = true; requested = true; }
        else if (requested) {
            if (pausePosition < 0) pausePosition = position;
            require(position == pausePosition, "device clock advanced while paused");
            if (++stable == 6) cancelled = true;
        }
        return true;
    }, &paused);
    require(result.cancelled && !result.success && !result.cleanupFailed && requested && stable == 6,
        "cancel while paused failed: " + result.error);
    cancelled = false; paused = false;
    result = platform::streamPcmAudio(format, 4800, reader, cancelled, {}, {}, &paused);
    require(result.success && !result.cleanupFailed, "pause cancellation leaked device: " + result.error);
    std::cout << "PASS silent device pause beyond ten-second watchdog, frozen clock/refill, exact resume bytes, mid-play pause cancellation and restart\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir directory;
    try { require(directory.isValid(), "temporary directory"); frames(directory.path()); displayRules(); playbackClock(); pauseClock(); }
    catch (const std::exception& error) { std::cerr << "FAIL " << error.what() << '\n'; return 1; }
    return 0;
}
