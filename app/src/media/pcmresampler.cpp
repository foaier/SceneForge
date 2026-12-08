#include "pcmresampler.h"
#include "pcmsample.h"
#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <numbers>
#include <numeric>
#include <stdexcept>

namespace sceneforge::media {
namespace {
constexpr int taps = 2 * PcmResampler::radius + 1;

}
PcmResampler::PcmResampler(int inputRate) : m_inputRate(inputRate)
{
    if (inputRate < 8000 || inputRate > 96000) throw std::invalid_argument("Unsupported PCM sample rate");
    if (inputRate == outputRate) return;
    // 常见整数比例使用精确相位；其他采样率用有界相位表插值，避免按最小公倍数分配巨量内存。
    m_phases = std::min(1024, outputRate / std::gcd(inputRate, outputRate));
    m_coefficients.resize(size_t(m_phases + 1) * taps);
    const double cutoff = .94 * std::min(1.0, double(outputRate) / inputRate);
    constexpr auto pi = std::numbers::pi_v<double>;
    for (int phase = 0; phase <= m_phases; ++phase) {
        const double fraction = double(phase) / m_phases;
        auto* weights = m_coefficients.data() + size_t(phase) * taps;
        double sum = 0;
        for (int tap = 0; tap < taps; ++tap) {
            const double distance = tap - radius - fraction;
            const double window = std::abs(distance) < radius
                ? .42 + .5 * std::cos(pi * distance / radius) + .08 * std::cos(2 * pi * distance / radius) : 0;
            const double sinc = std::abs(distance) < 1e-12 ? cutoff : std::sin(pi * cutoff * distance) / (pi * distance);
            weights[tap] = sinc * window; sum += weights[tap];
        }
        for (int tap = 0; tap < taps; ++tap) weights[tap] /= sum;
    }
}
bool PcmResampler::render(const WaveAudioInfo& format, qint64 sourceFrames, qint64 firstOutputFrame,
    qint64 outputFrames, const PcmFrameReader& readFrames, const std::atomic_bool& cancelled,
    std::vector<StereoSample>* output, QString* error) const
{
    if (firstOutputFrame < 0) { output->clear(); *error = QStringLiteral("重采样区间超出所选源片段。"); return false; }
    return renderFromSource(format, sourceFrames, 0, firstOutputFrame, outputFrames, readFrames, cancelled, output, error);
}
bool PcmResampler::renderFromSource(const WaveAudioInfo& format, qint64 sourceFrames, qint64 sourceOrigin,
    qint64 firstOutputFrame, qint64 outputFrames, const PcmFrameReader& readFrames, const std::atomic_bool& cancelled,
    std::vector<StereoSample>* output, QString* error) const
{
    output->clear(); error->clear();
    const auto stop = [&] {
        if (!cancelled.load()) return false;
        output->clear(); *error = QStringLiteral("重采样已取消，未采用部分结果。"); return true;
    };
    const auto fail = [&](const QString& message) { output->clear(); *error = message; return false; };
    if (stop()) return false;
    if (format.sampleRate != m_inputRate || !supportedPcmFormat(format) || sourceFrames <= 0
        || sourceFrames > maximumWaveFileLimit / format.frameBytes || sourceOrigin < 0 || sourceOrigin >= sourceFrames
        || firstOutputFrame < -86400LL * outputRate || firstOutputFrame > 86400LL * outputRate
        || outputFrames <= 0 || outputFrames > outputRate || !readFrames)
        return fail(QStringLiteral("重采样格式或区间无效，单块最多一秒输出。"));
    const auto firstNumerator = sourceOrigin * outputRate + firstOutputFrame * m_inputRate;
    const auto lastNumerator = firstNumerator + (outputFrames - 1) * m_inputRate;
    if (firstNumerator < 0 || lastNumerator >= sourceFrames * outputRate)
        return fail(QStringLiteral("重采样区间超出所选源片段。"));
    const int margin = m_inputRate == outputRate ? 0 : radius;
    const auto readFirst = std::max(qint64(0), firstNumerator / outputRate - margin);
    const auto readEnd = std::min(sourceFrames, lastNumerator / outputRate + margin + 1);
    try {
        const auto bytes = readFrames(readFirst, readEnd, error);
        if (stop()) return false;
        if (!error->isEmpty() || bytes.size() != (readEnd - readFirst) * format.frameBytes)
            return fail(error->isEmpty() ? QStringLiteral("重采样输入片段读取不完整。") : *error);
        std::vector<StereoSample> decoded(size_t(readEnd - readFirst));
        bool silent = true;
        for (qint64 frame = 0; frame < readEnd - readFirst; ++frame) {
            if ((frame & 1023) == 0 && stop()) return false;
            const auto* data = bytes.constData() + frame * format.frameBytes;
            double left = 0, right = 0;
            if (!decodePcmSample(data, format, &left)
                || (format.channels == 2 && !decodePcmSample(data + format.bitsPerSample / 8, format, &right)))
                return fail(QStringLiteral("混音输入含非有限浮点采样或非零未使用位。"));
            if (format.channels == 1) right = left;
            decoded[size_t(frame)] = {left, right}; silent = silent && left == 0 && right == 0;
        }
        output->resize(size_t(outputFrames), {0, 0});
        // 只对精确零值作快捷处理，避免常量近似导致不同分块的舍入差异。
        if (silent) return !stop();
        for (qint64 frame = 0; frame < outputFrames; ++frame) {
            if ((frame & 255) == 0 && stop()) return false;
            const auto numerator = firstNumerator + frame * m_inputRate;
            const auto center = numerator / outputRate;
            if (m_inputRate == outputRate) { (*output)[size_t(frame)] = decoded[size_t(center - readFirst)]; continue; }
            const auto phasePosition = (numerator % outputRate) * m_phases;
            const auto phase = phasePosition / outputRate;
            const double fraction = double(phasePosition % outputRate) / outputRate;
            const auto* weights = m_coefficients.data() + size_t(phase) * taps;
            const auto* next = weights + taps;
            StereoSample value{0, 0};
            for (int tap = 0; tap < taps; ++tap) {
                // 在调用方允许的源范围边缘延拓；普通裁切只传选区，余量模式传完整原件。
                const auto index = std::clamp(center + tap - radius, qint64(0), sourceFrames - 1) - readFirst;
                const auto& input = decoded[size_t(index)];
                const double weight = weights[tap] + (next[tap] - weights[tap]) * fraction;
                value[0] += input[0] * weight; value[1] += input[1] * weight;
            }
            (*output)[size_t(frame)] = value;
        }
    } catch (...) { return fail(QStringLiteral("重采样读取或运算异常，结果未完成。")); }
    return !stop();
}
} // 命名空间 sceneforge::media
