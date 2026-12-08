#include "../src/media/audioenvelope.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>

using namespace sceneforge::media;
namespace {
void require(bool condition, const std::string& message)
{
    if (!condition) throw std::runtime_error(message);
}

std::vector<std::array<double, 2>> render(const AudioEnvelope& envelope, std::int64_t first,
    std::int64_t count)
{
    std::atomic_bool cancelled{false}; std::string error;
    std::vector<std::array<double, 2>> output;
    const bool ok = renderAudioEnvelope(envelope, first, count, cancelled, &output, &error);
    require(ok, error); return output;
}

void independentGains()
{
    AudioEnvelope envelope;
    envelope.gainDb.keys = {{0, 0}, {48000, -12}};
    envelope.balance.keys = {{0, -1}, {48000, 1}};
    envelope.fadeIn = AudioFadeRange{0, 4800}; envelope.fadeOut = AudioFadeRange{24000, 48000};
    const auto all = render(envelope, 0, 48000);
    for (int sample = 0; sample < 48000; ++sample) {
        const double db = -12.0 * sample / 48000;
        const double level = std::exp(db * std::log(10.0) / 20);
        const double fade = std::min(1.0, sample / 4800.0)
            * (sample <= 24000 ? 1 : (48000 - sample) / 24000.0);
        const double left = sample <= 24000 ? 1 : (48000 - sample) / 24000.0;
        const double right = sample >= 24000 ? 1 : sample / 24000.0;
        require(std::abs(all[sample][0] - level * fade * left) < 1e-14
            && std::abs(all[sample][1] - level * fade * right) < 1e-14, "independent gain/fade/balance oracle");
    }
    require(render(envelope, 48000, 1)[0] == std::array<double, 2>{0, 0}, "fade end not silent");
    AudioEnvelope boost; boost.gainDb.value = 24;
    const auto boosted = render(boost, 0, 1)[0];
    require(boosted[0] > 15 && boosted[0] == boosted[1], "float gain was clipped or center changed");
    envelope.fadeIn = AudioFadeRange{0, 48000}; envelope.fadeOut = AudioFadeRange{0, 48000};
    envelope.gainDb = {}; envelope.balance = {};
    require(render(envelope, 24000, 1)[0] == std::array<double, 2>{.25, .25}, "overlapping fades must multiply");
    std::cout << "PASS independent sample gain, stereo balance, fades, overlap and float headroom\n";
}

void phaseAndInterpolation()
{
    AudioEnvelope envelope;
    envelope.gainDb.keys = {{0, -24, AudioEnvelopeInterpolation::Smooth}, {12000, 6, AudioEnvelopeInterpolation::Hold}, {24000, 0}};
    envelope.balance.keys = {{0, -1}, {23999, 1}};
    const auto all = render(envelope, 0, 48000);
    const double quarter = 1.0 / 4;
    const double level = std::pow(10.0, (-24 + 30 * (3 * quarter * quarter - 2 * quarter * quarter * quarter)) / 20);
    require(std::abs(all[3000][0] - level) < 1e-14, "smooth interpolation reference");
    require(std::abs(all[23999][1] - std::pow(10.0, 6.0 / 20)) < 1e-14
        && all[24000][1] == 1, "hold transition at exact sample");
    std::mt19937 generator(71289);
    for (int trial = 0; trial < 80; ++trial) {
        const int first = int(generator() % 47000), count = int(generator() % 1000) + 1;
        const auto selected = render(envelope, first, count);
        require(std::equal(selected.begin(), selected.end(), all.begin() + first), "random block read changed gain");
        auto cropped = envelope; cropped.offsetSamples = first;
        require(render(cropped, 0, count) == selected, "crop or split restarted content curve");
    }
    auto extended = envelope; extended.offsetSamples = -48000;
    require(render(extended, 48000, 20) == render(envelope, 0, 20), "negative source handles shifted curve");
    envelope.enabled = false;
    for (const auto& gains : render(envelope, 300, 48000))
        require(gains == std::array<double, 2>{1, 1}, "disabled automation did not restore source");
    std::cout << "PASS independent smooth/hold, random partition equality, crop phase, source handles and disable\n";
}

void failures()
{
    const std::vector<std::array<double, 2>> sentinel{{.123, -.456}};
    auto output = sentinel; std::atomic_bool cancelled{false}; std::string error;
    AudioEnvelope good;
    for (int kind = 0; kind < 8; ++kind) {
        auto invalid = good;
        if (kind == 0) invalid.gainDb.value = std::numeric_limits<double>::quiet_NaN();
        if (kind == 1) invalid.balance.value = 1.01;
        if (kind == 2) invalid.gainDb.keys = {{10, 0}, {10, 1}};
        if (kind == 3) invalid.balance.keys = {{0, 0, static_cast<AudioEnvelopeInterpolation>(99)}};
        if (kind == 4) invalid.fadeIn = AudioFadeRange{5, 5};
        if (kind == 5) invalid.offsetSamples = std::numeric_limits<std::int64_t>::max();
        if (kind == 6) invalid.gainDb.keys = {{-1, 0}};
        if (kind == 7) invalid.balance.keys = {{86400LL * 48000 + 1, 0}};
        invalid.enabled = false;
        require(!renderAudioEnvelope(invalid, 0, 1, cancelled, &output, &error)
            && output == sentinel && !error.empty(), "invalid or disabled payload changed output");
    }
    for (const auto first : {-1LL, 86400LL * 48000, std::numeric_limits<long long>::max()})
        require(!renderAudioEnvelope(good, first, 1, cancelled, &output, &error) && output == sentinel, "invalid sample range accepted");
    require(render(good, 86400LL * 48000 - 1, 1)[0] == std::array<double, 2>{1, 1}, "last sample of day rejected");
    cancelled = true;
    require(!renderAudioEnvelope(good, 0, 48000, cancelled, &output, &error) && output == sentinel, "cancel changed output");
    std::cout << "PASS strict limits, disabled validation, invalid interpolation, cancellation and failure atomicity\n";
}
}

int main()
{
    try { independentGains(); phaseAndInterpolation(); failures(); return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
