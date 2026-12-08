#include "audioenvelope.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace sceneforge::media {
namespace {
constexpr std::int64_t maximumSamples = 86400LL * 48000;

bool fail(std::string* error, const char* message)
{
    if (error) *error = message;
    return false;
}

bool curveValid(const AudioEnvelopeCurve& curve, double minimum, double maximum)
{
    const auto bounded = [&](double value) {
        return std::isfinite(value) && value >= minimum && value <= maximum;
    };
    if (!bounded(curve.value) || curve.keys.size() > 4096) return false;
    std::int64_t previous = -1;
    for (const auto& key : curve.keys) {
        if (key.sample <= previous || key.sample > maximumSamples || !bounded(key.value)) return false;
        switch (key.interpolation) {
        case AudioEnvelopeInterpolation::Linear:
        case AudioEnvelopeInterpolation::Hold:
        case AudioEnvelopeInterpolation::Smooth: break;
        default: return false;
        }
        previous = key.sample;
    }
    return true;
}

double evaluate(const AudioEnvelopeCurve& curve, std::int64_t sample, double fraction)
{
    if (curve.keys.empty()) return curve.value;
    const auto next = std::upper_bound(curve.keys.begin(), curve.keys.end(), sample,
        [](std::int64_t position, const AudioEnvelopeKey& key) { return position < key.sample; });
    if (next == curve.keys.begin()) return next->value;
    const auto& previous = *(next - 1);
    if (next == curve.keys.end() || previous.interpolation == AudioEnvelopeInterpolation::Hold)
        return previous.value;
    // 先减整数关键点，再加入不足一个采样的相位；长素材末尾也不丢失相邻采样之间的比例。
    double amount = (double(sample - previous.sample) + fraction) / double(next->sample - previous.sample);
    if (previous.interpolation == AudioEnvelopeInterpolation::Smooth)
        amount = amount * amount * (3 - 2 * amount);
    return std::lerp(previous.value, next->value, amount);
}

double fadePosition(const AudioFadeRange& fade, std::int64_t sample, double fraction)
{
    if (sample < fade.firstSample) return 0;
    if (sample >= fade.endSample) return 1;
    return (double(sample - fade.firstSample) + fraction) / double(fade.endSample - fade.firstSample);
}
}

bool validateAudioEnvelope(const AudioEnvelope& envelope, std::string* error)
{
    if (error) error->clear();
    if (envelope.offsetSamples < -maximumSamples || envelope.offsetSamples > maximumSamples
        || !curveValid(envelope.gainDb, -96, 24) || !curveValid(envelope.balance, -1, 1))
        return fail(error, "声音包络的内容位置、音量或左右平衡曲线无效。");
    for (const auto* fade : {&envelope.fadeIn, &envelope.fadeOut}) {
        if (*fade && ((*fade)->firstSample < 0 || (*fade)->endSample <= (*fade)->firstSample
            || (*fade)->endSample > maximumSamples))
            return fail(error, "声音淡入或淡出范围无效，终点须大于起点。");
    }
    return true;
}

bool renderAudioEnvelope(const AudioEnvelope& envelope, std::int64_t firstLocalSample,
    std::int64_t sampleCount, const std::atomic_bool& cancelled,
    std::vector<std::array<double, 2>>* output, std::string* error, int phaseNumerator, int phaseDenominator)
{
    if (!validateAudioEnvelope(envelope, error)) return false;
    if (!output || firstLocalSample < 0 || sampleCount <= 0 || sampleCount > 48000
        || firstLocalSample > maximumSamples - sampleCount || phaseDenominator < 1 || phaseDenominator > 192000
        || phaseNumerator < 0 || phaseNumerator >= phaseDenominator)
        return fail(error, "声音包络求值范围无效，每次应处理一秒以内的连续采样。");
    if (cancelled.load()) return fail(error, "声音包络求值已取消。");
    std::vector<std::array<double, 2>> result(static_cast<std::size_t>(sampleCount), {1, 1});
    if (envelope.enabled) for (std::int64_t i = 0; i < sampleCount; ++i) {
        if ((i % 256) == 0 && cancelled.load()) return fail(error, "声音包络求值已取消。");
        const auto contentSample = firstLocalSample + i + envelope.offsetSamples;
        const double fraction = double(phaseNumerator) / phaseDenominator;
        double gain = std::pow(10.0, evaluate(envelope.gainDb, contentSample, fraction) / 20.0);
        const double balance = evaluate(envelope.balance, contentSample, fraction);
        // 淡入与淡出重叠时相乘，保持各自的独立开关和精确端点。
        if (envelope.fadeIn) gain *= fadePosition(*envelope.fadeIn, contentSample, fraction);
        if (envelope.fadeOut) gain *= 1 - fadePosition(*envelope.fadeOut, contentSample, fraction);
        result[static_cast<std::size_t>(i)] = {gain * (balance > 0 ? 1 - balance : 1),
            gain * (balance < 0 ? 1 + balance : 1)};
    }
    if (cancelled.load()) return fail(error, "声音包络求值已取消。");
    *output = std::move(result);
    return true;
}

} // 命名空间 sceneforge::media
