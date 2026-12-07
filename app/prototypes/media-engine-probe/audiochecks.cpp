#include "probechecks.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <numbers>

namespace sceneforge::probe {

namespace {

void checkAudioGraph(bool actualFiles)
{
    auto settings = profile();
    // 文件必须经过 loader 的格式归一化，直接接 avformat 会遗漏混音必需的音频转换回调。
    Mlt::Producer dialogue(settings, actualFiles ? "loader" : "tone", actualFiles ? "fixtures/dialogue.wav" : nullptr);
    Mlt::Producer music(settings, actualFiles ? "loader" : "tone", actualFiles ? "fixtures/music.wav" : nullptr);
    require(dialogue.is_valid() && music.is_valid(), "tone service missing");
    dialogue.set("frequency", 440.0);
    dialogue.set("level", -12.0);
    music.set("frequency", 660.0);
    music.set("level", -18.0);
    Mlt::Playlist first(settings);
    Mlt::Playlist delayed(settings);
    require(first.append(dialogue, 0, 24) == 0 && delayed.blank(4) == 0
                && delayed.append(music, 0, 19) == 0, "audio playlists failed");
    Mlt::Tractor graph(settings);
    require(graph.set_track(first, 0) == 0 && graph.set_track(delayed, 1) == 0, "audio tracks failed");
    Mlt::Transition mix(settings, "mix");
    require(mix.is_valid(), "audio mix service missing");
    mix.set("sum", 1);
    mix.set("start", 1.0);
    mix.set("always_active", 1);
    graph.plant_transition(mix, 0, 1);
    double maxError = 0.0;
    // 真实取出混音 PCM，与独立正弦公式对照；不向声音设备输出测试音。
    for (int position = 0; position < 25; ++position) {
        auto frame = frameAt(graph, position);
        auto format = mlt_audio_f32le;
        int rate = 48000;
        int channels = 2;
        int samples = 1920;
        const auto *audio = static_cast<const float *>(frame->get_audio(format, rate, channels, samples));
        require(audio && format == mlt_audio_f32le && rate == 48000 && channels == 2 && samples == 1920,
                "mixed PCM format/sample count mismatch at frame=" + std::to_string(position)
                    + " format=" + std::to_string(format) + " samples=" + std::to_string(samples));
        for (int sample = 0; sample < samples; ++sample) {
            const auto sine = [actualFiles](double frequency, int index, double decibels) {
                const double value = std::pow(10.0, decibels / 20.0)
                    * std::sin(2.0 * std::numbers::pi * frequency * index / 48000.0);
                return actualFiles ? std::round(value * 32768.0) / 32768.0 : value;
            };
            const double expected = sine(440.0, position * 1920 + sample, -12.0)
                + (position >= 5 ? sine(660.0, (position - 5) * 1920 + sample, -18.0) : 0.0);
            for (int channel = 0; channel < 2; ++channel)
                maxError = std::max(maxError, std::abs(audio[sample * 2 + channel] - expected));
        }
    }
    std::cout << (actualFiles ? "Actual WAV files: " : "Synthetic tones: ")
              << "48000 stereo samples, delayed second track, max_error=" << maxError << '\n';
    require(maxError < 0.000002, "mixed PCM differs from independently calculated signal");
}

} // 匿名命名空间

void checkAudio() { checkAudioGraph(false); }
void checkFileAudio() { checkAudioGraph(true); }

void checkClock()
{
    // 独立整数公式累计一小时采样数，覆盖分数帧率的交替帧采样长度。
    bool exact = true;
    for (const auto rate : {std::array{24000, 1001}, std::array{30000, 1001}, std::array{60000, 1001}}) {
        auto settings = profile(rate[0], rate[1]);
        const auto frames = static_cast<int>(3600LL * rate[0] / rate[1]);
        std::int64_t accumulated = 0;
        std::int64_t maxDrift = 0;
        int mismatchedFrames = 0;
        int firstMismatch = -1;
        for (int position = 0; position < frames; ++position) {
            const auto boundary = [rate](std::int64_t frame) {
                return (frame * 48000 * rate[1] + rate[0] / 2) / rate[0];
            };
            const int samples = mlt_audio_calculate_frame_samples(settings.fps(), 48000, position);
            if (samples != boundary(position + 1) - boundary(position)) {
                ++mismatchedFrames;
                if (firstMismatch < 0)
                    firstMismatch = position;
            }
            accumulated += samples;
            maxDrift = std::max(maxDrift, std::abs(accumulated - boundary(position + 1)));
        }
        Mlt::Producer tone(settings, "tone");
        require(tone.is_valid(), "tone service missing");
        tone.set("length", frames + 1);
        tone.set_in_and_out(0, frames);
        for (const int position : {0, 1, 2, 99, frames - 1}) {
            auto frame = frameAt(tone, position);
            auto format = mlt_audio_f32le;
            int frequency = 48000;
            int channels = 2;
            int samples = 0;
            require(frame->get_audio(format, frequency, channels, samples) != nullptr, "fractional-rate PCM missing");
            const auto start = (static_cast<std::int64_t>(position) * 48000 * rate[1] + rate[0] / 2) / rate[0];
            const auto end = (static_cast<std::int64_t>(position + 1) * 48000 * rate[1] + rate[0] / 2) / rate[0];
            if (samples != end - start)
                exact = false;
        }
        std::cout << "rate=" << rate[0] << '/' << rate[1] << " frames=" << frames
                  << " samples=" << accumulated << " mismatched_frames=" << mismatchedFrames
                  << " first_mismatch=" << firstMismatch << " max_cumulative_sample_drift=" << maxDrift
                  << " (arithmetic, not one-hour playback)\n";
        exact = exact && mismatchedFrames == 0 && maxDrift == 0;
    }
    require(exact, "fractional-rate native helper is not sample-exact; integration gate remains OPEN");
}

} // 命名空间 sceneforge::probe
