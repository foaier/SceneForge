#include "sequencefineedit.h"
#include "sequencesync.h"
#include "sequencehandles.h"
#include "sequencegroups.h"
#include "sequencelocks.h"
#include "sequencesplice.h"
#include <QSet>
#include <algorithm>
#include <stdexcept>
#include <type_traits>

namespace sceneforge::project {
namespace {
void check(bool ok, const QString& message) { if (!ok) throw std::invalid_argument(message.toUtf8().toStdString()); }
struct Planner {
    EditSequenceDraft result;
    const SequenceFineEditRequest& request;
    QStringList notices;
    QStringList affected;
    template<class Tracks> bool edit(Tracks& tracks) {
        for (auto& track : tracks) {
            const auto found = std::find_if(track.clips.cbegin(), track.clips.cend(), [&](const auto& clip) { return clip.id == request.clipId; });
            if (found == track.clips.cend()) continue;
            const auto index = std::distance(track.clips.cbegin(), found);
            const auto original = *found;
            using Clip = std::decay_t<decltype(original)>;
            constexpr bool audio = std::is_same_v<Clip, SequenceAudioClip>;
            const auto range = sequenceClipRange(original, result.frameRate); const auto delta = request.delta;
            const auto maximum = audio ? 86400LL * 48000 : media::FrameTime(result.frameRate).maximumFrame();
            check(delta >= -maximum && delta <= maximum, QStringLiteral("位移超出 24 小时范围。"));
            const auto neighbor = [&](bool left) {
                qsizetype selected = -1;
                for (qsizetype i = 0; i < track.clips.size(); ++i) if (i != index) {
                    const auto span = sequenceClipRange(track.clips[i], result.frameRate);
                    if ((left ? span.last == range.first : span.first == range.last)) {
                        check(selected < 0, QStringLiteral("切点处有多个相邻声音，无法确定操作对象；请先整理重叠内容。")); selected = i;
                    }
                }
                check(selected >= 0, QStringLiteral("滚动／滑动需要同轨精确相邻的片段，不能越过空隙。"));
                return selected;
            };
            const auto change = [&](qsizetype at, SequenceClipRange span) {
                affected.append(track.clips[at].id); track.clips[at] = trimSequenceClip(track.clips[at], span, result.frameRate);
            };
            affected.append(original.id);
            const bool ripple = request.operation.startsWith("ripple-");
            if (request.operation == "slip") {
                track.clips[index] = slipSequenceClip(original, delta, result.frameRate);
                notices.append(QStringLiteral("滑移只改变所选片段读取的来源内容，片段位置、时长及其他内容保持。"));
            } else if (request.operation == "slide") {
                const auto left = neighbor(true), right = neighbor(false);
                const auto a = sequenceClipRange(track.clips[left], result.frameRate), b = sequenceClipRange(track.clips[right], result.frameRate);
                change(left, {a.first, a.last + delta}); change(right, {b.first + delta, b.last});
                auto moved = original; positionSequenceClip(&moved, range.first + delta, result.frameRate); track.clips[index] = moved;
                notices.append(QStringLiteral("滑动保留中间片段的内容和时长，移动其位置，同时调整前后相邻片段，三段总区间不变。"));
            } else if (request.operation == "roll") {
                const bool left = request.edge == "in"; const auto other = neighbor(left);
                const auto adjacent = sequenceClipRange(track.clips[other], result.frameRate);
                change(index, left ? SequenceClipRange{range.first + delta, range.last} : SequenceClipRange{range.first, range.last + delta});
                change(other, left ? SequenceClipRange{adjacent.first, adjacent.last + delta} : SequenceClipRange{adjacent.first + delta, adjacent.last});
                notices.append(QStringLiteral("滚动只移动两段的公共切点，两段总区间及其他内容保持。"));
            } else if (request.operation == "delete" || request.operation == "ripple-delete") {
                track.clips.removeAt(index);
                notices.append(QStringLiteral("删除所选片段实例，原素材保留。"));
            } else {
                const bool head = request.edge == "in";
                auto trimmed = trimSequenceClip(original, head ? SequenceClipRange{range.first + delta, range.last}
                    : SequenceClipRange{range.first, range.last + delta}, result.frameRate);
                if (ripple && head) positionSequenceClip(&trimmed, range.first, result.frameRate);
                track.clips[index] = trimmed;
                notices.append(ripple ? QStringLiteral("涟漪裁剪保持片段放入起点，时长变化由目标轨及所选范围共同让位或合拢。")
                    : QStringLiteral("普通裁剪只改变所选入点或出点，其他内容保持原位；空隙或声音重叠须核对。"));
            }
            if (ripple) {
                check(!request.rippleIds.contains(track.id), QStringLiteral("目标轨已自动包含，不能重复选择。"));
                auto scope = request.rippleIds; scope.prepend(track.id);
                qint64 first = range.first, last = range.last; bool insert = false;
                if (request.operation != "ripple-delete") {
                    const bool head = request.edge == "in"; insert = head ? delta < 0 : delta > 0;
                    if (head) { first = range.first; last = range.first + (delta < 0 ? -delta : delta); }
                    else if (delta < 0) { first = range.last + delta; last = range.last; }
                    else { first = range.last; last = range.last + delta; }
                }
                spliceSequenceRange(&result, audio, first, last, insert, scope, {original.id},
                    request.operation + '|' + original.id + '|' + request.edge + '|' + QString::number(delta), &notices);
            }
            notices.prepend(QStringLiteral("所选轨道“%1”，位移 %2 %3；预览列出全部实际变化。")
                .arg(track.name).arg(delta).arg(audio ? QStringLiteral("采样（48 kHz）") : QStringLiteral("帧")));
            return true;
        }
        return false;
    }
};
}
bool planSequenceFineEdit(const EditSequenceDraft& sequence, const SequenceFineEditRequest& request,
    SequenceFineEditPlan* result, QString* error)
{
    if (error) error->clear();
    if (!result || &result->sequence == &sequence || !validateEditSequence(sequence, error)) return false;
    try {
        const bool remove = request.operation == "delete" || request.operation == "ripple-delete";
        const bool edge = request.operation == "trim" || request.operation == "ripple-trim" || request.operation == "roll";
        check(remove || edge || request.operation == "slip" || request.operation == "slide", QStringLiteral("精剪操作无效。"));
        check((edge ? request.edge == "in" || request.edge == "out" : request.edge.isEmpty())
            && (remove ? request.delta == 0 : request.delta != 0), QStringLiteral("请选择有效入出点和非零位移；删除操作不接受位移。"));
        check(request.operation.startsWith("ripple-") || request.rippleIds.isEmpty(), QStringLiteral("只有涟漪操作可以选择同时调整的范围。"));
        Planner plan{sequence, request, {}, {}};
        check(plan.edit(plan.result.videoTracks) || plan.edit(plan.result.audioTracks) || plan.edit(plan.result.graphicTracks), QStringLiteral("所选片段已不存在。"));
        pruneSequenceGroups(&plan.result);
        if (!validateSequenceLockedEdit(sequence, plan.result, error)) return false;
        if (!validateEditSequence(plan.result, error)) {
            if (error) *error += QStringLiteral(" 请检查来源余量、相邻片段长度、同轨碰撞和版本边界；未应用任何变更。"); return false;
        }
        for (const auto& group : sequence.groups) if (std::any_of(group.memberIds.cbegin(), group.memberIds.cend(), [&](const auto& id) { return plan.affected.contains(id); }))
            plan.notices.append(QStringLiteral("影响当前版本分组“%1”；其他版本的独立实例保持。").arg(group.name));
        bool handles = false;
        const auto scan = [&](const auto& tracks) { for (const auto& track : tracks) for (const auto& clip : track.clips)
            if (clip.window && clip.window->sourceHandles) handles = true; };
        scan(plan.result.videoTracks); scan(plan.result.audioTracks);
        if (handles) plan.notices.append(QStringLiteral("此版本使用原件余量。不会补帧、补静音或变速；声音按原入点相位读取完整原件，旧裁切边缘的滤波可能变化，请试听。"));
        if (!sequence.subtitleBindings.isEmpty()) plan.notices.append(QStringLiteral("请复核字幕映射；本次没有自动确认字幕或建立持久同步关系。"));
        appendSequenceSyncNotices(sequence, plan.result, &plan.notices);
        *result = {std::move(plan.result), std::move(plan.notices)}; return true;
    } catch (const std::exception& failure) { if (error) *error = QString::fromUtf8(failure.what()); return false; }
}
}
