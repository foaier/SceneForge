#include "editsequencehistory.h"
#include "editsequencecodec.h"
#include <QDateTime>
#include <QSet>
#include <QUuid>

namespace sceneforge::project {
namespace {
bool fail(QString* error, const QString& message)
{ if (error) *error = message; return false; }
bool identity(const QString& value)
{ const auto id = QUuid::fromString(value); return !id.isNull() && id.toString(QUuid::WithoutBraces) == value; }
}
bool sameSequenceContent(EditSequenceDraft left, EditSequenceDraft right)
{
    // 撤销和恢复使用新修订以使旧窗口失效，不能把修订号本身算作内容差异。
    left.revisionId = right.revisionId;
    return left == right;
}
const SequenceHistoryEntry* sequenceHistoryEntry(const SequenceEditHistory& history, const QString& id)
{
    for (const auto& entry : history.entries) if (entry.id == id) return &entry;
    return nullptr;
}
bool validateSequenceHistory(const SequenceEditHistory& history, const EditSequenceDraft& current, QString* error)
{
    if (error) error->clear();
    if (!validateEditSequence(current, error)) return false;
    if (history.versionId != current.versionId || history.entries.isEmpty() || history.entries.size() > 1000)
        return fail(error, QStringLiteral("剪辑历史归属或条目数量无效。"));
    QSet<QString> ids;
    for (const auto& entry : history.entries) {
        if (!identity(entry.id) || ids.contains(entry.id) || entry.summary.trimmed().isEmpty()
            || entry.summary.size() > 500 || entry.summary.contains(QChar::Null)
            || !entry.createdAt.endsWith('Z') || !QDateTime::fromString(entry.createdAt, Qt::ISODateWithMs).isValid()
            || (ids.isEmpty() ? !entry.parentId.isEmpty() : !ids.contains(entry.parentId)))
            return fail(error, QStringLiteral("剪辑历史身份、父节点、时间或说明损坏。"));
        if (!validateEditSequence(entry.sequence, error)) return false;
        if (entry.sequence.versionId != current.versionId || entry.sequence.sequenceId != current.sequenceId
            || entry.sequence.episodeId != current.episodeId || entry.sequence.parentVersionId != current.parentVersionId)
            return fail(error, QStringLiteral("剪辑历史快照属于其他序列、版本或剧集。"));
        ids.insert(entry.id);
    }
    const auto* active = sequenceHistoryEntry(history, history.currentId);
    if (!active || !sameSequenceContent(active->sequence, current))
        return fail(error, QStringLiteral("剪辑当前内容与历史位置不一致，未自动重写历史。"));
    auto parent = history.currentId;
    QSet<QString> redo;
    for (const auto& id : history.redoIds) {
        const auto* entry = sequenceHistoryEntry(history, id);
        if (!entry || redo.contains(id) || entry->parentId != parent)
            return fail(error, QStringLiteral("剪辑重做链与当前历史分支不一致。"));
        redo.insert(id); parent = id;
    }
    return true;
}
bool appendSequenceHistory(SequenceEditHistory* history, const EditSequenceDraft& sequence, const QString& summary, QString* error)
{
    if (!history) return fail(error, QStringLiteral("缺少剪辑历史接收对象。"));
    if (history->entries.size() >= 1000)
        return fail(error, QStringLiteral("该版本已保留 1000 条历史。请复制为新版本继续编辑，原版本及其历史会保留。"));
    auto candidate = *history;
    candidate.versionId = sequence.versionId;
    SequenceHistoryEntry entry{QUuid::createUuid().toString(QUuid::WithoutBraces), candidate.currentId,
        QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs), summary, sequence};
    candidate.currentId = entry.id; candidate.entries.append(std::move(entry)); candidate.redoIds.clear();
    if (!validateSequenceHistory(candidate, sequence, error)) return false;
    *history = std::move(candidate); return true;
}
bool moveSequenceHistory(SequenceEditHistory* history, const SequenceHistoryMove& move, const EditSequenceDraft& candidate, QString* error)
{
    if (!history || history->versionId != move.versionId || history->currentId != move.expectedCurrentId)
        return fail(error, QStringLiteral("剪辑历史位置已变化，请重新查看后操作。"));
    const auto* active = sequenceHistoryEntry(*history, history->currentId);
    const auto* target = sequenceHistoryEntry(*history, move.targetId);
    if (!active || !target || !sameSequenceContent(target->sequence, candidate)
        || (move.redo ? history->redoIds.isEmpty() || history->redoIds.first() != target->id : active->parentId != target->id))
        return fail(error, QStringLiteral("撤销/重做目标与历史分支或候选内容不符。"));
    auto changed = *history;
    if (move.redo) changed.redoIds.removeFirst();
    else changed.redoIds.prepend(changed.currentId);
    changed.currentId = target->id;
    if (!validateSequenceHistory(changed, candidate, error)) return false;
    *history = std::move(changed); return true;
}
} // 命名空间 sceneforge::project
