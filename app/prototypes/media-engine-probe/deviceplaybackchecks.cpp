#include "deviceplaybackgraph.h"
#include "../../src/media/pcmsample.h"
#include "../../src/platform/pcmaudiostream.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <numbers>

namespace sceneforge::probe {
namespace {

enum class PlaybackCase { Complete, PauseResume, CancelPaused, AudioFailure, VideoFailure };

double expectedSample(int frequency, std::int64_t position, int decibels)
{
    const auto wave = std::pow(10.0, decibels / 20.0)
        * std::sin(2.0 * std::numbers::pi * frequency * (position % 48000) / 48000.0);
    return std::round(wave * 32768.0) / 32768.0;
}

void runPlayback(const PlaybackLayout &layout, int startFrame, PlaybackCase test)
{
    const FrameSampleClock clock(layout.rate, 1001, 48000);
    DeviceProbeAudio audio(layout, startFrame);
    DeviceProbeVideo video(layout);
    if (test == PlaybackCase::AudioFailure) audio.failAtFrame(layout.firstEnd);
    const auto firstSample = clock.sampleBoundary(startFrame);
    const auto endSample = clock.sampleBoundary(layout.end);
    const auto total = endSample - firstSample;
    const auto musicStart = clock.sampleBoundary(3);
    media::WaveAudioInfo format;
    format.channels = 2;
    format.sampleRate = 48000;
    format.bitsPerSample = 32;
    format.frameBytes = 8;
    format.floatingPoint = true;
    std::atomic_bool cancelled(false), paused(false);
    qint64 readSamples = 0, lastPlayed = 0, pausedPosition = -1;
    int lastFrame = -1, callbacks = 0, pictureChecks = 0, frozen = 0;
    bool pauseRequested = false;
    bool sawFirst = false, sawGap = false, sawSecond = false;
    std::string callbackError;
    const auto reader = [&](char *bytes, qint64 size) -> qint64 {
        try {
            const auto received = audio.read(bytes, size);
            if (received != size) return received;
            for (qint64 sample = 0; sample < size / 8; ++sample) {
                const auto absolute = firstSample + readSamples + sample;
                const double expected = expectedSample(440, absolute, -12)
                    + (absolute >= musicStart ? expectedSample(660, absolute - musicStart, -18) : 0.0);
                for (int channel = 0; channel < 2; ++channel) {
                    double actual = 0;
                    require(media::decodePcmSample(bytes + sample * 8 + channel * 4, format, &actual)
                                && actual == expected, "device PCM repeated, skipped or misaligned samples");
                }
            }
            readSamples += size / 8;
            // 先核对真实文件混音，再将设备输入静音；不会突然向用户播放正弦测试声。
            std::fill_n(bytes, size, char{});
            return size;
        } catch (const std::exception &error) {
            callbackError = error.what();
            return -1;
        }
    };
    const auto position = [&](qint64 played) {
        try {
            ++callbacks;
            require(played >= lastPlayed && played <= total, "device clock outside playback range");
            lastPlayed = played;
            const auto absolute = firstSample + std::min(played, total - 1);
            const auto frame = static_cast<int>(clock.frameContainingSample(absolute));
            require(clock.sampleBoundary(frame) <= absolute && clock.sampleBoundary(frame + 1) > absolute,
                    "device sample maps outside selected video frame");
            if (test == PlaybackCase::VideoFailure && played >= 4800) {
                callbackError = "injected presentation failure";
                return false;
            }
            if (frame != lastFrame) {
                video.verifyFrame(frame);
                ++pictureChecks;
                lastFrame = frame;
                sawFirst |= frame < layout.firstEnd;
                sawGap |= frame >= layout.firstEnd && frame < layout.secondStart;
                sawSecond |= frame >= layout.secondStart;
            }
            if ((test == PlaybackCase::PauseResume || test == PlaybackCase::CancelPaused) && !pauseRequested
                && played >= 4800) {
                pauseRequested = true;
                paused = true;
            } else if (paused.load()) {
                if (pausedPosition < 0) pausedPosition = played;
                require(played == pausedPosition, "device pause advanced audio/video clock");
                if (++frozen == 6) {
                    if (test == PlaybackCase::CancelPaused) cancelled = true;
                    else paused = false;
                }
            }
            return true;
        } catch (const std::exception &error) {
            callbackError = error.what();
            return false;
        }
    };
    const auto result = platform::streamPcmAudio(format, total, reader, cancelled, {}, position, &paused);
    const auto detail = ": " + result.error.toStdString() + " / " + audio.error().toStdString() + " / " + callbackError;
    require(!result.cleanupFailed, "device buffers were not released" + detail);
    require(result.maximumBufferedBytes <= 4 * 9600 * 4 && audio.maximumPendingBytes() <= 2002 * 8,
            "streaming playback exceeded its bounded PCM buffers");
    if (test == PlaybackCase::CancelPaused) {
        require(result.cancelled && !result.success && frozen == 6 && callbackError.empty(),
                "paused playback cancellation failed" + detail);
    } else if (test == PlaybackCase::AudioFailure) {
        require(!result.success && !result.cancelled && !audio.error().isEmpty()
                    && callbackError.empty() && callbacks > 0 && lastPlayed > 0,
                "source failure silently became successful playback" + detail);
    } else if (test == PlaybackCase::VideoFailure) {
        require(!result.success && !result.cancelled && callbackError == "injected presentation failure",
                "presentation failure was ignored" + detail);
    } else {
        require(result.success && !result.cancelled && readSamples == total
                    && result.submittedBytes == total * 4 && callbacks > 0 && pictureChecks > 0,
                "device playback did not finish with exact PCM submission" + detail);
        if (startFrame == 0)
            require(sawFirst && sawGap && sawSecond, "device playback missed a shot or blank interval");
        if (test == PlaybackCase::PauseResume)
            require(pauseRequested && frozen == 6, "device pause/resume was not exercised");
    }
    std::cout << "device rate=" << layout.rate << "/1001 start_frame=" << startFrame
              << " case=" << static_cast<int>(test) << " verified_pcm_frames=" << readSamples
              << " played=" << result.playedFrames << " decoded_pictures=" << pictureChecks
              << " frozen_callbacks=" << frozen << " pending_bytes=" << audio.maximumPendingBytes()
              << " device_buffer_bytes=" << result.maximumBufferedBytes << '\n';
}

} // 匿名命名空间

void checkDevicePlayback()
{
    for (const int numerator : {24000, 30000, 60000}) {
        const PlaybackLayout layout(numerator);
        // 每次定位都归还旧设备缓冲并重建独立音/画图，旧图不跨线程共享。
        runPlayback(layout, 0, PlaybackCase::PauseResume);
        runPlayback(layout, layout.secondStart + 1, PlaybackCase::Complete);
        runPlayback(layout, 2, PlaybackCase::CancelPaused);
        runPlayback(layout, 0, PlaybackCase::AudioFailure);
        runPlayback(layout, 0, PlaybackCase::VideoFailure);
        runPlayback(layout, layout.end - 3, PlaybackCase::Complete);
    }
    std::cout << "actual silent device drives two trimmed video files and gap; no screen/long-playback claim\n";
}

} // 命名空间 sceneforge::probe
