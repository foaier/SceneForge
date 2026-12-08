#include "sequencetransitionrender.h"
#include "transitionframe.h"

#include <stdexcept>

namespace sceneforge::media {
namespace {
VideoTransitionStyle style(const QString& kind)
{
    if (kind == "dissolve") return VideoTransitionStyle::Dissolve;
    if (kind == "black") return VideoTransitionStyle::FadeThroughBlack;
    if (kind == "wipeLeft") return VideoTransitionStyle::WipeLeft;
    if (kind == "wipeRight") return VideoTransitionStyle::WipeRight;
    if (kind == "wipeUp") return VideoTransitionStyle::WipeUp;
    if (kind == "wipeDown") return VideoTransitionStyle::WipeDown;
    throw std::invalid_argument("不支持该画面转场类型。");
}
}

bool renderSequenceVideoTrack(const SequenceRenderSnapshot& snapshot, SequenceVideoSourcePool* pool,
    const project::SequenceVideoTrack& track, const QList<project::ResolvedVideoTransition>& transitions,
    qint64 position, const std::atomic_bool& cancelled, QImage* canvas, QString* error)
{
    if (error) error->clear();
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    if (!pool || !canvas || canvas->isNull() || canvas->format() != QImage::Format_RGBA64)
        return fail(QStringLiteral("缺少画面轨或转场画布。"));
    try {
        const auto draw = [&](const project::SequenceVideoClip& clip, QImage* target) {
            if (cancelled.load()) return fail(QStringLiteral("画面轨合成已取消。"));
            const auto* source = findSequenceRenderSource(snapshot, clip.source.assetId, clip.source.streamIndex);
            if (!source) return fail(QStringLiteral("画面或转场的实际来源已失效。"));
            const auto native = project::sequenceVideoSourcePosition(clip, snapshot.sequence.frameRate, position - clip.startFrame);
            return compositeSequenceEffectLayer(target, pool->renderLayer(*source, native, clip.effects), error);
        };
        const project::ResolvedVideoTransition* selected = nullptr;
        for (const auto& value : transitions)
            if (value.window.trackId == track.id && position >= value.window.firstFrame && position < value.window.endFrame) {
                if (selected) return fail(QStringLiteral("同一帧有多个重叠转场，未输出不确定的合成结果。"));
                selected = &value;
            }
        auto result = *canvas;
        if (selected) {
            const auto& window = selected->window;
            const auto count = window.endFrame - window.firstFrame, frame = position - window.firstFrame, last = count - 1;
            auto before = result, after = result;
            const bool black = selected->value.kind == "black";
            const bool leftNeeded = frame < last && (!black || frame * 2 < last);
            const bool rightNeeded = frame > 0 && (!black || frame * 2 > last);
            // 每端先按自己的效果栈／混合方式合成到相同下层，再作转场；上层轨道随后正常遮挡。
            if (leftNeeded && window.left && !draw(*window.left, &before)) return false;
            if (rightNeeded && window.right && !draw(*window.right, &after)) return false;
            if (cancelled.load()) return fail(QStringLiteral("画面转场已取消。"));
            if (!mixTransitionFrames(before, after, style(selected->value.kind), frame, count, &result, error)) return false;
        } else {
            for (const auto& clip : track.clips)
                if (position >= clip.startFrame && position < clip.startFrame + project::sequenceVideoFrameCount(clip, snapshot.sequence.frameRate))
                    if (!draw(clip, &result)) return false;
        }
        if (cancelled.load()) return fail(QStringLiteral("画面轨合成已取消。"));
        *canvas = std::move(result); return true;
    } catch (const std::exception& failure) { return fail(QString::fromUtf8(failure.what())); }
}

} // 命名空间 sceneforge::media
