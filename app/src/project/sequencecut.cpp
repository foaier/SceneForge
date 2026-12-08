#include "sequencecut.h"
#include "editsequencetiming.h"
#include "sequencegraphictiming.h"
#include "sequencelocks.h"
#include "sequencesync.h"
#include "sequencetransitionedges.h"
#include <QUuid>
#include <algorithm>
#include <stdexcept>

namespace sceneforge::project {
namespace {
void check(bool ok, const QString& message) { if (!ok) throw std::invalid_argument(message.toStdString()); }
template<class Clip> void split(Clip* left, Clip* right, qint64 position, media::FrameRate rate)
{
    if constexpr (requires { left->startFrame; }) {
        check(position > left->startFrame && position < left->startFrame + sequenceVideoFrameCount(*left, rate),
            QStringLiteral("切点须位于画面片段内部，不能产生空片段。"));
        auto a = captureSequenceVideoWindow(*left, rate), b = a;
        a.last = b.first = media::frameBoundary(position, rate);
        setSequenceVideoWindow(left, a, rate); setSequenceVideoWindow(right, b, rate);
    } else if constexpr (requires { left->startSample; }) {
        const auto count = sequenceAudioSampleCount(*left);
        check(position > left->startSample && position < left->startSample + count,
            QStringLiteral("切点须位于声音片段内部，使用序列 48 kHz 采样位置。"));
        const auto original = left->window.value_or(SequenceAudioWindow{0, count});
        const auto cut = original.first + position - left->startSample;
        left->window = SequenceAudioWindow{original.first, cut, original.sourceHandles};
        right->window = SequenceAudioWindow{cut, original.last, original.sourceHandles};
        right->startSample = position;
    } else {
        check(position > media::frameAtBoundary(left->start, rate) && position < media::frameAtBoundary(left->end, rate),
            QStringLiteral("切点须位于图形或图片片段内部，不能产生空片段。"));
        const auto cut = media::frameBoundary(position, rate);
        trimSequenceGraphic(right,cut,right->end); left->end = cut;
    }
}
template<class Clip> void append(const Clip& first, Clip* next, media::FrameRate rate)
{
    if constexpr (requires { next->startFrame; }) {
        const auto before = next->startFrame;
        next->startFrame = first.startFrame + sequenceVideoFrameCount(first, rate);
        moveSequenceVideoTiming(next, before, rate);
    } else if constexpr (requires { next->startSample; }) next->startSample = first.startSample + sequenceAudioSampleCount(first);
    else {
        // 保留图形的精确持续时间，接续点直接取前段的原有边界。
        const auto negativeDuration = media::subtractFrameBoundaries(next->start, next->end);
        next->start = first.end; next->end = media::subtractFrameBoundaries(first.end, negativeDuration);
    }
}
template<class Clip> void merge(Clip* first, const Clip& next, media::FrameRate rate)
{
    auto comparable = next; comparable.id = first->id;
    if constexpr (requires { first->startFrame; }) {
        check(first->window && next.window && first->window->sourceHandles == next.window->sourceHandles && first->window->origin == next.window->origin
            && first->window->last == next.window->first
            && first->startFrame + sequenceVideoFrameCount(*first, rate) == next.startFrame,
            QStringLiteral("只能合并相邻且取样基准相同的画面选区；不同来源可用接续拼接保留独立片段。"));
        comparable.startFrame = first->startFrame; comparable.timelineFrames = first->timelineFrames;
        comparable.timing = first->timing; comparable.window = first->window;
        check(comparable == *first, QStringLiteral("两段的素材、镜头来源或其他设置不同，不能无损合并。"));
        auto window = *first->window; window.last = next.window->last; setSequenceVideoWindow(first, window, rate);
    } else if constexpr (requires { first->startSample; }) {
        check(first->window && next.window && first->window->sourceHandles == next.window->sourceHandles && first->window->last == next.window->first
            && first->startSample + sequenceAudioSampleCount(*first) == next.startSample,
            QStringLiteral("只能合并相邻且原取样范围连续的声音选区；其他声音可用接续拼接。"));
        comparable.startSample = first->startSample; comparable.window = first->window;
        check(comparable == *first, QStringLiteral("两段的录音来源、音量、静音或对白关系不同，不能无损合并。"));
        first->window->last = next.window->last;
    } else {
        check(first->end == next.start, QStringLiteral("图形或图片选区须精确相邻才能合并。"));
        if (first->animation || next.animation) {
            check(first->animation.has_value() && next.animation.has_value(),QStringLiteral("两段图形的动画设置不同，不能无损合并。"));
            GraphicAnimation expected; QString error;
            check(trimGraphicAnimation(*first->animation,media::subtractFrameBoundaries(next.start,first->start),&expected,&error),error);
            check(expected == *next.animation,QStringLiteral("两段动画的内容时间或曲线不连续，不能无损合并。"));
            comparable.animation = first->animation;
        }
        comparable.start = first->start; comparable.end = first->end;
        check(comparable == *first, QStringLiteral("两段图形的样式、名称或图片来源不同，不能无损合并。"));
        first->end = next.end;
    }
}
}
bool planSequenceCut(const EditSequenceDraft& sequence, const SequenceCutRequest& request, SequenceCutPlan* output, QString* error)
{
    if (error) error->clear();
    if (!output || !validateEditSequence(sequence, error)) return false;
    try {
        const bool splitting = request.operation == "split", merging = request.operation == "merge";
        check(splitting || merging || request.operation == "append", QStringLiteral("剪辑操作类型无效。"));
        check(!request.firstId.isEmpty() && (splitting ? request.secondId.isEmpty()
            : !request.secondId.isEmpty() && request.secondId != request.firstId && request.position == 0), QStringLiteral("剪辑选择范围无效。"));
        auto candidate = sequence; bool found = false; QString newId;
        const auto operate = [&](auto& tracks) {
            for (auto& track : tracks) {
                const auto first = std::find_if(track.clips.cbegin(), track.clips.cend(), [&](const auto& c) { return c.id == request.firstId; });
                if (first == track.clips.cend()) continue;
                found = true; const auto index = std::distance(track.clips.cbegin(), first);
                auto a = *first;
                if (splitting) {
                    auto b = a;
                    // 同一旧修订与切点生成稳定候选身份，预览与提交看到的是同一新片段。
                    newId = QUuid::createUuidV5(QUuid(a.id), (sequence.revisionId + ":" + QString::number(request.position)).toUtf8()).toString(QUuid::WithoutBraces);
                    b.id = newId; split(&a, &b, request.position, sequence.frameRate);
                    track.clips[index] = a; track.clips.insert(index + 1, b);
                } else {
                    const auto second = std::find_if(track.clips.cbegin(), track.clips.cend(), [&](const auto& c) { return c.id == request.secondId; });
                    check(second != track.clips.cend(), QStringLiteral("请在同一轨道选择两个不同片段。"));
                    const auto other = std::distance(track.clips.cbegin(), second); auto b = *second;
                    if (merging) { merge(&a, b, sequence.frameRate); track.clips[index] = a; track.clips.removeAt(other); }
                    else { append(a, &b, sequence.frameRate); track.clips[other] = b; }
                }
                return;
            }
        };
        operate(candidate.videoTracks); if (!found) operate(candidate.audioTracks); if (!found) operate(candidate.graphicTracks);
        check(found, QStringLiteral("所选片段已不存在，请重新读取。"));
        QStringList notices;
        for (auto& group : candidate.groups) {
            if (splitting && group.memberIds.contains(request.firstId)) group.memberIds.insert(group.memberIds.indexOf(request.firstId) + 1, newId);
            if (merging && group.memberIds.contains(request.secondId)) {
                if (!group.memberIds.contains(request.firstId)) group.memberIds.insert(group.memberIds.indexOf(request.secondId), request.firstId);
                group.memberIds.removeAll(request.secondId);
            }
            if (group.memberIds.contains(request.firstId) || group.memberIds.contains(request.secondId))
                notices.append(QStringLiteral("影响当前版本分组“%1”；其他版本的独立实例不变。").arg(group.name));
        }
        if (splitting) inheritSequenceSyncMember(&candidate, request.firstId, newId);
        if (merging) mergeSequenceSyncMembers(&candidate, request.firstId, request.secondId);
        if (splitting) for (auto& transition : candidate.videoTransitions)
            if (transition.leftClipId == request.firstId) transition.leftClipId = newId;
        if (merging) {
            const auto removed = candidate.videoTransitions.removeIf([&](const auto& transition) {
                // 合并移除内部切点及其边缘效果，不能把原内部淡入淡出静默移到整体外缘。
                return transition.leftClipId == request.firstId || transition.rightClipId == request.secondId;
            });
            for (auto& transition : candidate.videoTransitions)
                if (transition.leftClipId == request.secondId) transition.leftClipId = request.firstId;
            if (removed) notices.append(QStringLiteral("合并会移除原内部切点上的 %1 项转场／淡入淡出；可整体撤销恢复。").arg(removed));
        }
        if (!validateEditSequence(candidate, error) || !validateSequenceLockedEdit(sequence, candidate, error)) return false;
        appendSequenceSyncNotices(sequence, candidate, &notices);
        appendSequenceTransitionNotices(candidate, &notices);
        notices.prepend(splitting
            ? QStringLiteral("只拆分所选片段。左右两段连续覆盖原播放范围，左段保留身份，右段继承来源、设置和分组；其他轨道不移动。")
            : merging ? QStringLiteral("消除两段之间的切点，保留第一段身份；第二段所属分组改为引用合并后的片段。其他片段保持原位。")
            : QStringLiteral("把第二片段移到第一片段结束处，保留两个独立片段及原生取样范围；其他片段保持原位，原位置可能留下空隙。"));
        if (!sequence.subtitleBindings.isEmpty()) notices.append(QStringLiteral("字幕仍独立保留；剪辑结构或位置变化后，请在字幕关联中复核时间映射。"));
        *output = {std::move(candidate), std::move(notices)}; return true;
    } catch (const std::exception& failure) {
        if (error) *error = QString::fromUtf8(failure.what()); return false;
    }
}
}
