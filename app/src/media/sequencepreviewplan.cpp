#include "sequencepreviewplan.h"
#include <algorithm>
#include <numeric>

namespace sceneforge::media {
bool makeSequencePreviewPlan(const project::EditSequenceDraft& sequence, qint64 firstFrame, qint64 endFrame,
    int maximumDimension, SequencePreviewPlan* output, QString* error)
{
    if (error) error->clear();
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    if (!output || !project::validateEditSequence(sequence, error)) return false;
    if (maximumDimension != 320 && maximumDimension != 640 && maximumDimension != 1280)
        return fail(QStringLiteral("请选择 320、640 或 1280 的预览长边规格。"));
    const FrameTime clock(sequence.frameRate); qint64 count = 0, contentSamples = 0;
    for (const auto& track : sequence.videoTracks) for (const auto& clip : track.clips) {
        const auto end = clip.startFrame + clip.sourceOut - clip.sourceIn;
        count = std::max(count, end); contentSamples = std::max<qint64>(contentSamples, clock.sampleAt(end, 48000));
    }
    for (const auto& track : sequence.audioTracks) for (const auto& clip : track.clips) {
        const auto end = clip.startSample + FrameTime::resampledLength(clip.sourceOut - clip.sourceIn, clip.sourceSampleRate, 48000);
        count = std::max<qint64>(count, clock.frameAtSample(end - 1, 48000) + 1);
        contentSamples = std::max<qint64>(contentSamples, end);
    }
    if (endFrame == -1) endFrame = count;
    if (firstFrame < 0 || endFrame <= firstFrame || endFrame > count)
        return fail(QStringLiteral("预览区间须位于实际剪辑范围内，空剪辑不能播放。"));
    const int divisor = std::gcd(sequence.width, sequence.height);
    const int unitWidth = sequence.width / divisor, unitHeight = sequence.height / divisor;
    const int scale = std::min(divisor, maximumDimension / std::max(unitWidth, unitHeight));
    // 无法精确保留画幅时要求选择更大的预览规格，不悄悄改变显示比例。
    if (scale <= 0 || scale * unitWidth < 16 || scale * unitHeight < 16)
        return fail(QStringLiteral("当前画幅在所选预览规格下过小，请提高预览规格。"));
    SequencePreviewPlan plan; plan.firstFrame = firstFrame; plan.endFrame = endFrame; plan.maximumDimension = maximumDimension;
    plan.firstSample = clock.sampleAt(firstFrame, 48000);
    // 声音终点可位于最后一视频帧内，不把补齐画面帧误当成额外的真实声音范围。
    plan.endSample = std::min<qint64>(clock.sampleAt(endFrame, 48000), contentSamples);
    plan.displaySize = {scale * unitWidth, scale * unitHeight};
    const qint64 bytesPerFrame = qint64(plan.displaySize.width()) * plan.displaySize.height() * 8;
    const auto audioBytes = (plan.endSample - plan.firstSample) * 4;
    if (audioBytes >= maximumSequencePreviewBytes || endFrame - firstFrame > (maximumSequencePreviewBytes - audioBytes) / bytesPerFrame)
        return fail(QStringLiteral("所选区间的画面和声音预览副本超过 2 GiB，请缩小区间或降低预览规格。"));
    plan.pictureBytes = bytesPerFrame * (endFrame - firstFrame);
    *output = plan; return true;
}
QVariantMap sequencePreviewPlanView(const SequencePreviewPlan& plan, FrameRate rate)
{
    return {{"ready", true}, {"firstFrame", plan.firstFrame}, {"endFrame", plan.endFrame},
        {"firstSample", plan.firstSample}, {"endSample", plan.endSample},
        {"width", plan.displaySize.width()}, {"height", plan.displaySize.height()},
        {"durationSeconds", (plan.endSample - plan.firstSample) / 48000.0},
        {"startSeconds", plan.firstSample / 48000.0}, {"pictureBytes", plan.pictureBytes},
        {"frameRate", QVariantMap{{"numerator", rate.numerator}, {"denominator", rate.denominator}}}};
}
} // 命名空间 sceneforge::media
