#include "sequenceaudioautomation.h"
#include "editsequence.h"
#include <numeric>
#include <stdexcept>

namespace sceneforge::project {
namespace {
media::FrameBoundary time(qint64 sample, qint64 rate)
{
    const auto divisor = std::gcd(sample,rate);
    return {sample/divisor,rate/divisor};
}
bool fail(QString* error, const QString& message)
{ if (error) *error = message; return false; }
}
media::FrameBoundary sequenceAudioSourceStart(const SequenceAudioClip& clip)
{
    if (clip.sourceSampleRate < 8000 || clip.sourceSampleRate > 192000)
        throw std::invalid_argument("声音素材采样率无效。");
    return media::subtractFrameBoundaries(time(clip.sourceIn,clip.sourceSampleRate),
        time(clip.window ? -clip.window->first : 0,48000));
}
bool validateSequenceAudioAutomation(const SequenceAudioClip& clip, QString* error)
{
    if (error) error->clear();
    if (!clip.automation) return true;
    const auto& automation = *clip.automation; const auto& anchor = automation.sourceAnchor;
    if (clip.sourceSampleRate < 8000 || clip.sourceSampleRate > 192000 || clip.sourceSampleCount <= 0
        || clip.sourceSampleCount > 86400LL*clip.sourceSampleRate || !media::validFrameBoundary(anchor)
        || anchor.numerator < 0 || std::lcm(qint64(48000),qint64(clip.sourceSampleRate)) % anchor.denominator != 0)
        return fail(error,QStringLiteral("声音自动化的原素材时间基准无效。"));
    // 先约去公因数；剩余乘积最多为 24 小时 × 192 kHz × 48 kHz，标准 64 位整数足够。
    const auto divisor = std::gcd(anchor.denominator,std::int64_t(clip.sourceSampleRate));
    if (anchor.numerator*(clip.sourceSampleRate/divisor) > clip.sourceSampleCount*(anchor.denominator/divisor))
        return fail(error,QStringLiteral("声音自动化的原素材起点超出实际来源。"));
    std::string failure;
    if (automation.envelope.offsetSamples != 0 || !media::validateAudioEnvelope(automation.envelope,&failure))
        return fail(error,failure.empty() ? QStringLiteral("片段包络偏移由素材映射确定，不能另行修改。") : QString::fromStdString(failure));
    return true;
}
bool renderSequenceAudioAutomation(const SequenceAudioClip& clip, qint64 clipLocalSample,
    qint64 count, const std::atomic_bool& cancelled, std::vector<std::array<double,2>>* output, QString* error)
{
    if (!validateSequenceAudioAutomation(clip,error)) return false;
    try {
        media::AudioEnvelope envelope; int numerator = 0, denominator = 1;
        if (clip.automation) {
            envelope = clip.automation->envelope;
            const auto difference = media::subtractFrameBoundaries(sequenceAudioSourceStart(clip),clip.automation->sourceAnchor);
            const auto divisor = std::gcd(difference.denominator,std::int64_t(48000));
            const auto scaled = difference.numerator*(48000/divisor);
            denominator = int(difference.denominator/divisor);
            envelope.offsetSamples = scaled/denominator; numerator = int(scaled%denominator);
            if (numerator < 0) { --envelope.offsetSamples; numerator += denominator; }
        }
        std::string failure;
        if (!media::renderAudioEnvelope(envelope,clipLocalSample,count,cancelled,output,&failure,numerator,denominator))
            return fail(error,QString::fromStdString(failure));
        return true;
    } catch (const std::exception&) { return fail(error,QStringLiteral("声音自动化的采样对应超出支持范围。")); }
}
} // 命名空间 sceneforge::project
