#include "editsequenceformat.h"
#include "editsequencetiming.h"
#include "../media/frameratemapping.h"
#include <stdexcept>

namespace sceneforge::project {
bool planSequenceFormat(const EditSequenceDraft& source, const SequenceFormat& format,
                        EditSequenceDraft* result, QStringList* notices, QString* error)
{
    if (error) error->clear();
    const auto fail = [&](const QString& text) { if (error) *error = text; return false; };
    if (!result || result == &source || !notices)
        return fail(QStringLiteral("规格预览需要独立的接收对象，不能覆盖原版本。"));
    if (!validateEditSequence(source, error)) return false;
    try {
        auto candidate = source;
        candidate.width = format.width; candidate.height = format.height; candidate.channels = format.channels;
        candidate.frameRate = media::FrameTime(format.frameRate).rate();
        QStringList warnings;
        if (candidate.frameRate != source.frameRate) {
            int quantized = 0;
            for (auto& track : candidate.videoTracks) for (auto& clip : track.clips) {
                const auto oldStart = clip.startFrame;
                const auto oldEnd = oldStart + sequenceVideoFrameCount(clip, source.frameRate);
                QPair<qint64, qint64> range;
                if (clip.window) range = {media::frameAtBoundary(clip.window->first, candidate.frameRate), media::frameAtBoundary(clip.window->last, candidate.frameRate)};
                else { clip.timing = captureSequenceVideoTiming(clip, source.frameRate); range = sequenceVideoTimingRange(*clip.timing, candidate.frameRate); }
                const auto [start, end] = range;
                if (end <= start)
                    return fail(QStringLiteral("换帧率后有片段短于一个目标帧，未删除片段。请先延长该片段或选择更高帧率。"));
                // 重复修改始终从精确锚点换算，共享切点不随中间帧率的量化逐渐偏移。
                clip.startFrame = start;
                const auto natural = naturalSequenceVideoFrames(clip, candidate.frameRate);
                clip.timelineFrames = !clip.window && end - start == natural ? 0 : end - start;
                if (media::frameBoundary(oldStart, source.frameRate) != media::frameBoundary(start, candidate.frameRate)
                    || media::frameBoundary(oldEnd, source.frameRate) != media::frameBoundary(end, candidate.frameRate)) ++quantized;
            }
            warnings.append(QStringLiteral("从保留的精确边界映射位置，%1 个视频片段边界需要对齐到目标帧。反复换帧率不累计取整误差；画面采用重复或抽取源帧，未生成运动插值。").arg(quantized));
            warnings.append(QStringLiteral("声音和字幕采样位置保持不变；请复核量化后的镜头切点及字幕关联。"));
            if (!candidate.graphicTracks.isEmpty())
                warnings.append(QStringLiteral("标题与形状保留精确起止时间，并对齐到最近目标帧；不足一个目标帧的图形将拒绝本次规格修改。"));
            if (!candidate.annotations.isEmpty())
                warnings.append(QStringLiteral("标记、注释和待办保留精确时间，显示位置对齐到最近目标帧，反复换帧率不累计偏移。"));
        }
        if (candidate.width != source.width || candidate.height != source.height)
            warnings.append(QStringLiteral("按新画幅等比例适配画面，余下区域留黑边；不自动裁切主体。放大不能恢复原素材细节。"));
        if (candidate.channels != source.channels)
            warnings.append(candidate.channels == 1
                ? QStringLiteral("单声道输出将混音的左右声道各取一半相加；反相声音可能抵消，请试听核对。")
                : QStringLiteral("立体声输出保留素材左右声道；单声道素材在两侧同声播放，不自动产生空间声场。"));
        if (!validateEditSequence(candidate, error)) return false;
        *result = std::move(candidate); *notices = std::move(warnings); return true;
    } catch (const std::exception&) {
        return fail(QStringLiteral("帧率或换算后的边界超出支持范围，原版本保持不变。"));
    }
}
} // 命名空间 sceneforge::project
