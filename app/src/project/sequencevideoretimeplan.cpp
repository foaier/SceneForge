#include "sequencevideoretimeplan.h"
#include "sequencelocks.h"
#include "sequencesync.h"
#include <stdexcept>

namespace sceneforge::project {
namespace {
void check(bool ok, const QString& text) { if (!ok) throw std::invalid_argument(text.toUtf8().toStdString()); }
}
bool planSequenceVideoRetime(const EditSequenceDraft& sequence, const SequenceVideoRetimeRequest& request,
                           SequenceVideoRetimePlan* output, QString* error)
{
    if (error) error->clear();
    if (!output || !validateEditSequence(sequence, error)) return false;
    try {
        check(media::validPlaybackSpeed(request.speed) && request.freezeFrame >= -1,
            QStringLiteral("倍速请使用约分后的分数，分子与分母为 1–1000，比例为 1/16–16。"));
        const bool freeze = request.freezeFrame >= 0;
        check(freeze ? request.speed == media::PlaybackSpeed{} && !request.reverse && request.freezeDuration > 0
            : request.freezeDuration == 0, QStringLiteral("定格须指定原素材帧号与持续帧数，不能同时变速或倒放。"));
        auto result = sequence;
        for (auto& track : result.videoTracks) for (auto& clip : track.clips) if (clip.id == request.clipId) {
            check(request.sourceIn >= 0 && request.sourceOut > request.sourceIn && request.sourceOut <= clip.sourceFrameCount,
                QStringLiteral("原素材入出点无效，出点不含在播放范围内。"));
            check(!freeze || (request.freezeFrame >= request.sourceIn && request.freezeFrame < request.sourceOut),
                QStringLiteral("定格帧须位于所选原素材入出点内。"));
            const auto previousLength = sequenceVideoFrameCount(clip, sequence.frameRate);
            const bool whole = !clip.window || (clip.window->first == clip.window->origin.start
                && clip.window->last == media::shiftFrameBoundary(clip.window->origin.start, clip.window->origin.durationFrames, clip.window->origin.durationRate));
            if (whole && clip.sourceIn == request.sourceIn && clip.sourceOut == request.sourceOut
                && clip.retime.value_or(SequenceVideoRetime{}) == SequenceVideoRetime{request.speed, request.reverse, request.freezeFrame}
                && (!freeze || previousLength == request.freezeDuration)) {
                *output = {sequence, {QStringLiteral("播放方式及原素材选区没有变化。")}}; return true;
            }
            clip.sourceIn = request.sourceIn; clip.sourceOut = request.sourceOut;
            clip.retime = freeze || request.reverse || request.speed != media::PlaybackSpeed{}
                ? std::optional(SequenceVideoRetime{request.speed, request.reverse, request.freezeFrame}) : std::nullopt;
            const auto duration = freeze ? request.freezeDuration : naturalSequenceVideoFrames(clip, sequence.frameRate);
            const media::FrameTime clock(sequence.frameRate);
            check(duration > 0 && duration <= clock.maximumFrame() - clip.startFrame, QStringLiteral("变速或定格后的长度超过版本范围。"));
            const auto first = media::frameBoundary(clip.startFrame, sequence.frameRate);
            // 每次明确指定新的原生选区，以当前放入起点建立独立取样基准；后续拆分共享它。
            setSequenceVideoWindow(&clip, {{first, sequence.frameRate, duration}, first,
                media::shiftFrameBoundary(first, duration, sequence.frameRate)}, sequence.frameRate);
            if (!validateEditSequence(result, error) || !validateSequenceLockedEdit(sequence, result, error)) return false;
            QStringList notices{
                QStringLiteral("所选片段由 %1 帧变为 %2 帧，放入起点保持；其他片段不自动移动。延长与同轨内容重叠时须先让位。").arg(previousLength).arg(duration),
                freeze ? QStringLiteral("所有输出帧读取原素材第 %1 帧；基于原素材帧号的效果也固定在该帧。").arg(request.freezeFrame)
                    : QStringLiteral("按 %1/%2 倍速%3读取原素材，采用重复／抽取帧，不生成运动插值。")
                        .arg(request.speed.numerator).arg(request.speed.denominator).arg(request.reverse ? QStringLiteral("倒序") : QStringLiteral("正序")),
                QStringLiteral("声音、字幕和绝对标记保持原时间；需复核声音与画面的同步。原件及原素材坐标的效果关键帧不改写。")};
            appendSequenceSyncNotices(sequence, result, &notices);
            *output = {std::move(result), std::move(notices)}; return true;
        }
        check(false, QStringLiteral("所选画面片段已不存在，请重新读取。"));
    } catch (const std::exception& failure) { if (error) *error = QString::fromUtf8(failure.what()); }
    return false;
}
} // 命名空间 sceneforge::project
