#include "sequencelocks.h"
#include "sequencegroups.h"
#include <QSet>
#include <algorithm>

namespace sceneforge::project {
namespace {
QSet<QString> lockable(const EditSequenceDraft& sequence)
{
    auto ids = sequenceContentIds(sequence);
    for (const auto& track : sequence.videoTracks) ids.insert(track.id);
    for (const auto& track : sequence.audioTracks) ids.insert(track.id);
    for (const auto& track : sequence.graphicTracks) ids.insert(track.id);
    return ids;
}
template<class Tracks> void compareTracks(const Tracks& before, const Tracks& after,
    const QStringList& locked, QStringList* changes)
{
    for (qsizetype i = 0; i < before.size(); ++i) {
        const auto& track = before[i];
        const auto found = std::find_if(after.cbegin(), after.cend(), [&](const auto& t) { return t.id == track.id; });
        const bool sameLayer = found != after.cend() && std::distance(after.cbegin(), found) == i;
        if (locked.contains(track.id) && (!sameLayer || *found != track)) changes->append(track.id);
        for (const auto& clip : track.clips) if (locked.contains(clip.id)) {
            bool unchanged = sameLayer;
            if (unchanged) {
                if constexpr (requires { track.visible; }) unchanged = found->visible == track.visible;
                else unchanged = found->muted == track.muted && found->automation == track.automation;
                const auto candidate = std::find_if(found->clips.cbegin(), found->clips.cend(), [&](const auto& c) { return c.id == clip.id; });
                unchanged = unchanged && candidate != found->clips.cend() && *candidate == clip;
            }
            if (!unchanged) changes->append(clip.id);
        }
    }
}
}
bool validateSequenceLocks(const EditSequenceDraft& sequence, QString* error)
{
    const auto available = lockable(sequence); QSet<QString> seen;
    for (const auto& id : sequence.lockedIds) {
        if (!available.contains(id) || seen.contains(id)) {
            if (error) *error = QStringLiteral("锁定对象重复或已不存在，只能锁定轨道、片段或字幕关联。");
            return false;
        }
        seen.insert(id);
    }
    return true;
}
QStringList sequenceLockedChanges(const EditSequenceDraft& before, const EditSequenceDraft& after)
{
    QStringList result;
    if (before.lockedIds.isEmpty()) return result;
    if (before.frameRate != after.frameRate || before.sampleRate != after.sampleRate
        || before.width != after.width || before.height != after.height || before.channels != after.channels)
        return before.lockedIds;
    compareTracks(before.videoTracks, after.videoTracks, before.lockedIds, &result);
    compareTracks(before.audioTracks, after.audioTracks, before.lockedIds, &result);
    compareTracks(before.graphicTracks, after.graphicTracks, before.lockedIds, &result);
    for (const auto& track : before.videoTracks) for (const auto& clip : track.clips)
        if (before.lockedIds.contains(track.id) || before.lockedIds.contains(clip.id)) {
            const auto related = [&](const EditSequenceDraft& sequence) {
                QList<SequenceVideoTransition> values;
                for (const auto& transition : sequence.videoTransitions)
                    if (transition.leftClipId == clip.id || transition.rightClipId == clip.id) values.append(transition);
                return values;
            };
            if (related(before) != related(after)) result.append(before.lockedIds.contains(track.id) ? track.id : clip.id);
        }
    for (qsizetype i = 0; i < before.subtitleBindings.size(); ++i) {
        const auto& link = before.subtitleBindings[i];
        if (!before.lockedIds.contains(link.id)) continue;
        if (i >= after.subtitleBindings.size() || after.subtitleBindings[i] != link) result.append(link.id);
    }
    return result;
}
bool validateSequenceLockedEdit(const EditSequenceDraft& before, const EditSequenceDraft& after, QString* error)
{
    if (before.lockedIds != after.lockedIds) {
        // 现有对象解锁必须独立提交；独立复用新对象可同时继承来源锁。
        auto unchanged = after; unchanged.lockedIds = before.lockedIds; unchanged.revisionId = before.revisionId;
        if (unchanged != before) {
            const auto existing = lockable(before);
            const bool removed = std::any_of(before.lockedIds.cbegin(), before.lockedIds.cend(), [&](const auto& id) { return !after.lockedIds.contains(id); });
            const bool changedExisting = std::any_of(after.lockedIds.cbegin(), after.lockedIds.cend(), [&](const auto& id) {
                return !before.lockedIds.contains(id) && existing.contains(id);
            });
            if (removed || changedExisting) {
                if (error) *error = QStringLiteral("已有对象的锁定或解锁须单独保存，不能同时修改剪辑内容。");
                return false;
            }
        }
    }
    if (!sequenceLockedChanges(before, after).isEmpty()) {
        if (error) *error = QStringLiteral("操作涉及已锁定的轨道或片段，未应用任何变更。请先在“锁定保护”中检查并解除对应锁定。");
        return false;
    }
    return validateSequenceLocks(after, error);
}
void pruneSequenceLocks(EditSequenceDraft* sequence)
{
    const auto available = lockable(*sequence);
    sequence->lockedIds.removeIf([&](const auto& id) { return !available.contains(id); });
}
}
