#include "sequencesync.h"
#include "sequencesyncpoint.h"
#include <QUuid>
#include <algorithm>
#include <stdexcept>

namespace sceneforge::project {
namespace {
bool uuid(const QString& text)
{ const QUuid id(text); return !id.isNull() && id.toString(QUuid::WithoutBraces) == text; }
bool digest(const QString& text)
{ return text.size() == 64 && std::all_of(text.cbegin(), text.cend(), [](QChar c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }); }
const SequenceSyncMember* member(const SequenceSyncGroup& group, const QString& id)
{ for (const auto& m : group.members) if (m.contentId == id) return &m; return nullptr; }
}
bool validateSequenceSyncGroups(const EditSequenceDraft& sequence, QSet<QString>* identities, QString* error)
{
    const auto fail = [&](const QString& text) { if (error) *error = text; return false; };
    if (!identities || sequence.syncGroups.size() > 2000) return fail(QStringLiteral("同步组数量或校验上下文无效。"));
    QSet<QString> membership, groupIds; qsizetype count = 0;
    for (const auto& group : sequence.syncGroups) groupIds.insert(group.id);
    for (const auto& group : sequence.syncGroups) {
        if (!uuid(group.id) || identities->contains(group.id) || !uuid(group.referenceId) || group.name.trimmed().isEmpty()
            || group.name.size() > 200 || group.name.contains(QChar::Null) || group.members.isEmpty())
            return fail(QStringLiteral("同步组身份、名称或成员无效。"));
        identities->insert(group.id); count += group.members.size();
        if (count > 20000) return fail(QStringLiteral("同步成员总数超过 20000。"));
        for (const auto& m : group.members) {
            if (!uuid(m.contentId) || membership.contains(m.contentId) || !digest(m.sourceKey)
                || !media::validFrameBoundary(m.point.timeline) || !media::validFrameBoundary(m.point.source) || m.point.source.numerator < 0)
                return fail(QStringLiteral("同步成员重复、来源身份或时间基准无效；一个片段只能属于一个同步组。"));
            if (groupIds.contains(m.contentId) || (identities->contains(m.contentId) && !captureSequenceSyncPoint(sequence, m.contentId)))
                return fail(QStringLiteral("同步成员不能指向轨道、标记或分组。"));
            membership.insert(m.contentId);
        }
        if (!member(group, group.referenceId)) return fail(QStringLiteral("同步参照不在该组的已保存成员中。"));
    }
    // 删除内容后保留基准并显示缺失，不能静默把剩余内容重新定义为已经同步。
    return true;
}
QList<SequenceSyncState> sequenceSyncStates(const EditSequenceDraft& sequence, const SequenceSyncGroup& group, const QString& referenceId)
{
    const auto reference = referenceId.isEmpty() ? group.referenceId : referenceId;
    const auto* baseline = member(group, reference); const auto currentReference = captureSequenceSyncPoint(sequence, reference);
    const bool usable = baseline && currentReference && baseline->sourceKey == currentReference->sourceKey
        && !sequenceSyncTimeRemapped(sequence, reference);
    const auto referenceDelta = usable ? sequenceSyncDelta(baseline->point, currentReference->point) : SequenceSyncDelta{};
    QList<SequenceSyncState> result;
    for (const auto& m : group.members) {
        SequenceSyncState state{m.contentId, {}, {}, {}};
        const auto current = captureSequenceSyncPoint(sequence, m.contentId);
        if (!current) { state.status = "missing"; state.message = QStringLiteral("片段或字幕关联已删除；保留原同步基准。"); }
        else if (sequenceSyncTimeRemapped(sequence, m.contentId)) {
            state.status = "retimed"; state.message = QStringLiteral("画面已变速、倒放或定格，固定时间偏移不能证明全段同步；原基准保留，恢复正常播放后可重新核对。");
        }
        else if (current->sourceKey != m.sourceKey) { state.status = "source-changed"; state.message = QStringLiteral("来源或来源修订已改变，需要重新核对并设定基准。"); }
        else if (!usable) { state.status = "reference-unavailable"; state.message = QStringLiteral("参照已删除或来源改变，请选择仍有效的组内参照。"); }
        else {
            state.drift = subtractSequenceSyncDeltas(sequenceSyncDelta(m.point, current->point), referenceDelta);
            state.status = state.drift.numerator == 0 ? "aligned" : "drifted";
            state.message = state.drift.numerator == 0 ? QStringLiteral("与已确认的相对时间一致。")
                : QStringLiteral("相对参照偏移 %1/%2 秒（约 %3 个 48 kHz 采样）；正数表示内容较晚。")
                    .arg(state.drift.numerator).arg(state.drift.denominator).arg(sequenceSyncUnits(state.drift, 48000, 1));
        }
        result.append(state);
    }
    return result;
}
void appendSequenceSyncNotices(const EditSequenceDraft& before, const EditSequenceDraft& after, QStringList* notices)
{
    if (!notices) return;
    for (const auto& group : before.syncGroups) {
        bool changed = false;
        for (const auto& m : group.members) if (captureSequenceSyncPoint(before, m.contentId) != captureSequenceSyncPoint(after, m.contentId)) { changed = true; break; }
        if (!changed) continue;
        const auto found = std::find_if(after.syncGroups.cbegin(), after.syncGroups.cend(), [&](const auto& g) { return g.id == group.id; });
        if (found == after.syncGroups.cend()) continue;
        const auto states = sequenceSyncStates(after, *found);
        qsizetype drifted = 0, invalid = 0;
        for (const auto& state : states) { drifted += state.status == "drifted" ? 1 : 0; invalid += state.status != "drifted" && state.status != "aligned" ? 1 : 0; }
        notices->append(QStringLiteral("同步组“%1”（%2）：%3 项存在时间偏移，%4 项无法核对。原基准保留，可在同步关系中查看或重新同步。")
            .arg(group.name, group.linked ? QStringLiteral("移动联动开启") : QStringLiteral("已解除联动")).arg(drifted).arg(invalid));
    }
}
void inheritSequenceSyncMember(EditSequenceDraft* sequence, const QString& originalId, const QString& newId)
{
    for (auto& group : sequence->syncGroups) {
        const auto* original = member(group, originalId);
        if (original) { auto added = *original; added.contentId = newId; group.members.append(added); return; }
    }
}
void mergeSequenceSyncMembers(EditSequenceDraft* sequence, const QString& retainedId, const QString& removedId)
{
    const auto targetGroup = std::find_if(sequence->syncGroups.cbegin(), sequence->syncGroups.cend(), [&](const auto& g) { return member(g, retainedId) != nullptr; });
    const auto targetGroupId = targetGroup == sequence->syncGroups.cend() ? QString{} : targetGroup->id;
    for (auto& group : sequence->syncGroups) if (member(group, removedId)) {
        if (!targetGroupId.isEmpty() && targetGroupId != group.id) return;
        if (group.referenceId == removedId) group.referenceId = retainedId;
        if (member(group, retainedId)) group.members.removeIf([&](const auto& m) { return m.contentId == removedId; });
        else for (auto& m : group.members) if (m.contentId == removedId) m.contentId = retainedId;
        return;
    }
}
void remapSequenceSyncSources(const EditSequenceDraft& before, EditSequenceDraft* after, const QMap<QString, QString>& ids)
{
    QMap<QString, QString> originals;
    for (auto it = ids.cbegin(); it != ids.cend(); ++it) originals.insert(it.value(), it.key());
    for (auto& group : after->syncGroups) for (auto& m : group.members) {
        const auto originalId = originals.value(m.contentId);
        const auto old = captureSequenceSyncPoint(before, originalId), current = captureSequenceSyncPoint(*after, m.contentId);
        if (old && current && old->sourceKey == m.sourceKey) m.sourceKey = current->sourceKey;
    }
}
}
