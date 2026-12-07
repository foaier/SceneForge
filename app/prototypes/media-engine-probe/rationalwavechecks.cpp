#include "rationalwaveproducer.h"

#include <array>
#include <cmath>
#include <iostream>
#include <numbers>

namespace sceneforge::probe {

void checkRationalWaveGraph()
{
    for (const auto rate : {std::array{24000, 9188}, std::array{30000, 13453}, std::array{60000, 26907}}) {
        auto settings = profile(rate[0], 1001);
        const FrameSampleClock clock(rate[0], 1001, 48000);
        auto dialogue = std::make_shared<RationalWaveSource>(QStringLiteral("fixtures/dialogue-460s.wav"), clock, 0);
        constexpr int musicStart = 3;
        auto music = std::make_shared<RationalWaveSource>(QStringLiteral("fixtures/music-460s.wav"), clock, musicStart);
        require(media::probeWaveAudio(dialogue->path, &dialogue->format, &dialogue->error),
                "long dialogue WAV could not be read");
        require(media::probeWaveAudio(music->path, &music->format, &music->error), "long music WAV could not be read");
        auto dialogueProducer = rationalWaveProducer(settings, dialogue);
        auto musicProducer = rationalWaveProducer(settings, music);
        const int end = static_cast<int>(459LL * rate[0] / 1001);
        dialogueProducer->set("length", end + 1);
        musicProducer->set("length", end + 1);
        require(dialogueProducer->set_in_and_out(0, end) == 0
                    && musicProducer->set_in_and_out(0, end) == 0, "long producer active range failed");
        Mlt::Playlist first(settings);
        Mlt::Playlist second(settings);
        require(first.append(*dialogueProducer, 0, end) == 0 && second.blank(musicStart - 1) == 0
                    && second.append(*musicProducer, 0, end - musicStart) == 0, "rational sound playlist failed");
        Mlt::Tractor graph(settings);
        require(graph.set_track(first, 0) == 0 && graph.set_track(second, 1) == 0, "rational sound graph failed");
        Mlt::Transition mix(settings, "mix");
        require(mix.is_valid(), "rational mix service missing");
        mix.set("sum", 1);
        mix.set("start", 1.0);
        mix.set("always_active", 1);
        graph.plant_transition(mix, 0, 1);
        // 包含原生 float 首次偏离前后和来回定位；原件不是生成回调，而是真实长 PCM 文件。
        const std::array positions{0, 1, musicStart - 1, musicStart, musicStart + 1,
                                   rate[1] - 1, rate[1], rate[1] + 1, end - 1,
                                   musicStart, rate[1], 2, end - 2};
        double maximumError = 0;
        for (const int position : positions) {
            auto frame = frameAt(graph, position);
            auto format = mlt_audio_f32le;
            int frequency = 48000;
            int channels = 2;
            const auto start = clock.sampleBoundary(position);
            const auto finish = clock.sampleBoundary(position + 1);
            int samples = static_cast<int>(finish - start);
            auto *audio = static_cast<const float *>(frame->get_audio(format, frequency, channels, samples));
            require(dialogue->error.isEmpty() && music->error.isEmpty(), "rational WAV source failed");
            require(audio && format == mlt_audio_f32le && frequency == 48000 && channels == 2
                        && samples == finish - start, "rational mixed frame length mismatch at="
                            + std::to_string(position) + " expected=" + std::to_string(finish - start)
                            + " actual=" + std::to_string(samples));
            for (int sample = 0; sample < samples; ++sample) {
                const auto sine = [](int hz, std::int64_t index, double level) {
                    const double value = std::pow(10.0, level / 20.0)
                        * std::sin(2.0 * std::numbers::pi * hz * (index % 48000) / 48000.0);
                    return std::round(value * 32768.0) / 32768.0;
                };
                const double expected = sine(440, start + sample, -12)
                    + (position >= musicStart ? sine(660, start + sample - clock.sampleBoundary(musicStart), -18) : 0);
                for (int channel = 0; channel < 2; ++channel)
                    maximumError = std::max(maximumError, std::abs(audio[sample * 2 + channel] - expected));
            }
        }
        require(maximumError == 0.0, "rational mix output sample identity mismatch");
        dialogue->cancelled = true;
        auto cancelled = frameAt(*dialogueProducer, 0);
        auto format = mlt_audio_f32le;
        int frequency = 48000, channels = 2, samples = 0;
        cancelled->get_audio(format, frequency, channels, samples);
        require(!dialogue->error.isEmpty(), "cancelled source was silently accepted");
        const auto sourceError = dialogue->error;
        const auto framesBeforeRetry = dialogue->framesRead.load();
        dialogue->cancelled = false;
        auto afterFailure = frameAt(*dialogueProducer, 1);
        afterFailure->get_audio(format, frequency, channels, samples);
        require(dialogue->failed && dialogue->error == sourceError
                    && dialogue->framesRead == framesBeforeRetry,
                "later source reads cleared the first failure; a new source is required for retry");
        std::cout << "rational WAV bridge rate=" << rate[0] << "/1001 positions=" << positions.size()
                  << " max_pcm_error=" << maximumError << " cancellation_reported=1\n";
    }
}

} // 命名空间 sceneforge::probe
