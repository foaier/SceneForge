#include "sequencesyncplan.h"
#include "sequencesync.h"
#include "sequencesyncpoint.h"
#include "sequencemove.h"
#include "sequencelocks.h"
#include "editsequencetiming.h"
#include <QUuid>
#include <algorithm>
#include <stdexcept>

namespace sceneforge::project {
namespace {
void check(bool condition, const QString& message)
{ if (!condition) throw std::invalid_argument(message.toStdString()); }
void shift(EditSequenceDraft* sequence, const QString& id, SequenceSyncDelta offset)
{
    const auto frames = sequenceSyncUnits(offset, sequence->frameRate.numerator, sequence->frameRate.denominator);
    const auto samples = sequenceSyncUnits(offset, 48000, 1);
    for (auto& track : sequence->videoTracks) for (auto& clip : track.clips) if (clip.id == id) {
        const auto before = clip.startFrame; clip.startFrame += frames;
        moveSequenceVideoTiming(&clip, before, sequence->frameRate); return;
    }
    for (auto& track : sequence->audioTracks) for (auto& clip : track.clips) if (clip.id == id) {
        clip.startSample += samples; return;
    }
    for (auto& track : sequence->graphicTracks) for (auto& clip : track.clips) if (clip.id == id) {
        clip.start = media::shiftFrameBoundary(clip.start, frames, sequence->frameRate);
        clip.end = media::shiftFrameBoundary(clip.end, frames, sequence->frameRate); return;
    }
    for (auto& clip : sequence->subtitleBindings) if (clip.id == id) {
        if (samples) { clip.startSample += samples; clip.timelineDigest = QString(64, QLatin1Char('0')); }
        return;
    }
}
}
bool planSequenceSynchronization(const EditSequenceDraft& sequence, const SequenceSyncRequest& request,
    SequenceSyncPlan* output, QString* error)
{
    if (error) error->clear();
    if (!output || !validateEditSequence(sequence, error)) return false;
    try {
        const bool create = request.operation == "create", rebase = request.operation == "rebase";
        const bool resync = request.operation == "resync";
        check(create || rebase || resync || request.operation == "unlink" || request.operation == "relink"
            || request.operation == "remove", QStringLiteral("同步操作无效。"));
        auto result = sequence; QStringList notices;
        auto group = std::find_if(result.syncGroups.begin(), result.syncGroups.end(), [&](const auto& g) { return g.id == request.groupId; });
        check(create ? request.groupId.isEmpty() : group != result.syncGroups.end(), QStringLiteral("同步组已不存在或创建范围无效。"));
        check((create || rebase) || (request.name.isEmpty() && request.memberIds.isEmpty()), QStringLiteral("本次操作不能同时改写同步成员或名称。"));
        check(create || rebase || resync || request.referenceId.isEmpty(), QStringLiteral("本次操作不能更换同步参照。"));
        const auto items = sequenceMoveItems(sequence);
        if (!resync) for (const auto& item : items) if (item.locked) {
            const bool existing = !create && std::any_of(group->members.cbegin(), group->members.cend(), [&](const auto& m) { return m.contentId == item.id; });
            check(!existing && !request.memberIds.contains(item.id), QStringLiteral("同步关系涉及锁定片段，请先检查并解除对应锁定。"));
        }
        if (create || rebase) {
            const QSet<QString> selected(request.memberIds.cbegin(), request.memberIds.cend());
            check(selected.size() >= 2 && selected.size() == request.memberIds.size() && selected.contains(request.referenceId),
                QStringLiteral("请选择至少两个不同内容，并从中选择参照。"));
            SequenceSyncGroup candidate;
            if (!create) candidate = *group;
            else candidate.id = QUuid::createUuidV5(QUuid(sequence.revisionId),
                (request.name + ":" + request.memberIds.join(':')).toUtf8()).toString(QUuid::WithoutBraces);
            candidate.name = request.name.trimmed(); candidate.referenceId = request.referenceId; candidate.members.clear();
            for (const auto& id : request.memberIds) {
                check(!sequenceSyncTimeRemapped(sequence, id), QStringLiteral("变速、倒放或定格画面不能以固定偏移确认为全段同步；请先恢复正常播放或选择其他片段。"));
                const auto point = captureSequenceSyncPoint(sequence, id);
                check(point.has_value(), QStringLiteral("同步成员已不存在，请重新选择。"));
                candidate.members.append(*point);
            }
            if (create) result.syncGroups.append(candidate); else *group = candidate;
            notices.append(QStringLiteral("将当前相对位置确认为同步基准；不会自动检测声音、波形或口型是否对齐。请先播放核对。"));
            if (rebase) notices.append(QStringLiteral("本次会替换原同步基准与成员范围，原偏移不再用于重新同步；可通过撤销恢复。"));
        } else if (resync) {
            const auto reference = request.referenceId.isEmpty() ? group->referenceId : request.referenceId;
            check(std::any_of(group->members.cbegin(), group->members.cend(), [&](const auto& m) { return m.contentId == reference; }),
                QStringLiteral("参照必须是已保存的组内成员。"));
            const auto states = sequenceSyncStates(sequence, *group, reference);
            for (const auto& state : states) {
                check(state.status == "aligned" || state.status == "drifted",
                    QStringLiteral("同步成员或来源已失效，不能自动恢复；请核对成员及来源后重新设定基准。"));
                if (state.drift.numerator) { auto offset = state.drift; offset.numerator = -offset.numerator; shift(&result, state.contentId, offset); }
            }
            group->referenceId = reference;
            notices.append(QStringLiteral("以所选参照的当前位置恢复已确认的相对源时间；源内容、时长和其他同步组保持原状。"));
            notices.append(QStringLiteral("画面按当前版本帧、声音和字幕按 48 kHz 采样取最近位置；不足一帧或一个采样的剩余偏差仍会显示。"));
            for (const auto& state : sequenceSyncStates(result, *group)) if (state.status == "drifted") notices.append(state.message);
        } else if (request.operation == "remove") {
            result.syncGroups.erase(group);
            notices.append(QStringLiteral("删除本组同步基准与联动关系，实际片段保持原位；可撤销恢复。"));
        } else {
            group->linked = request.operation == "relink";
            notices.append(group->linked ? QStringLiteral("开启整组移动联动；已有时间偏移保留，请核对后按需重新同步。")
                : QStringLiteral("解除移动联动；保留原同步基准，可以独立移动后查看偏移并重新同步。"));
        }
        if (!validateEditSequence(result, error) || !validateSequenceLockedEdit(sequence, result, error)) return false;
        *output = {std::move(result), std::move(notices)}; return true;
    } catch (const std::exception& failure) { if (error) *error = QString::fromUtf8(failure.what()); return false; }
}
}
