#include "projectcontroller.h"
#include "editsequencediff.h"
#include <QUuid>
#include <algorithm>

namespace sceneforge::project {
namespace {
const EditSequenceDraft* selected(const ProjectDraft& draft, const QVariantMap& baseline)
{
    const auto version = baseline.value("sequence").toMap().value("versionId").toString();
    for (const auto& sequence : draft.editSequences) if (sequence.versionId == version) return &sequence;
    return nullptr;
}
QVariantMap failure(const QString& error) { return {{"ready", false}, {"error", error}}; }
}
QVariantMap ProjectController::editSequenceHistory(const QVariantMap& baseline) const
{
    ProjectInfo info; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline, &info, &draft, &error)) return failure(error);
    const auto* sequence = selected(draft, baseline); SequenceEditHistory history;
    if (!sequence) return failure(QStringLiteral("请选择已有剪辑版本。"));
    if (!m_repository.editSequenceHistory(*sequence, &history, &error)) return failure(error);
    const auto* active = sequenceHistoryEntry(history, history.currentId);
    QVariantList entries;
    for (auto it = history.entries.crbegin(); it != history.entries.crend(); ++it)
        entries.append(QVariantMap{{"id", it->id}, {"parentId", it->parentId}, {"createdAt", it->createdAt},
            {"summary", it->summary}, {"current", it->id == history.currentId}});
    return {{"ready", true}, {"entries", entries}, {"currentId", history.currentId},
        {"canUndo", active && !active->parentId.isEmpty()}, {"canRedo", !history.redoIds.isEmpty()}};
}
bool ProjectController::undoEditSequence(const QVariantMap& baseline) { return moveEditSequenceHistory(baseline, false); }
bool ProjectController::redoEditSequence(const QVariantMap& baseline) { return moveEditSequenceHistory(baseline, true); }
bool ProjectController::moveEditSequenceHistory(const QVariantMap& baseline, bool redo)
{
    if (!ensureNoPackageTask()) return false;
    ProjectInfo info; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline, &info, &draft, &error)) { setError(error); return false; }
    const auto* sequence = selected(draft, baseline); SequenceEditHistory history;
    if (!sequence || !m_repository.editSequenceHistory(*sequence, &history, &error)) { setError(error); return false; }
    const auto* current = sequenceHistoryEntry(history, history.currentId);
    const auto targetId = redo ? (history.redoIds.isEmpty() ? QString{} : history.redoIds.first()) : current->parentId;
    const auto* target = sequenceHistoryEntry(history, targetId);
    if (!target) { setError(redo ? QStringLiteral("没有可重做的剪辑操作。") : QStringLiteral("已到达该版本的历史起点。")); return false; }
    const SequenceHistoryMove move{sequence->versionId, history.currentId, targetId, redo};
    for (auto& candidate : draft.editSequences) if (candidate.versionId == move.versionId) {
        candidate = target->sequence; candidate.revisionId = QUuid::createUuid().toString(QUuid::WithoutBraces); break;
    }
    return commitAudioDraft(std::move(draft), redo ? QStringLiteral("已重做当前版本的剪辑操作。") : QStringLiteral("已撤销当前版本的剪辑操作。"), &move);
}
bool ProjectController::restoreEditSequenceHistory(const QVariantMap& baseline, const QString& entryId, bool confirmed)
{
    if (!confirmed) { setError(QStringLiteral("请先比较差异并确认恢复；当前剪辑会继续保留在历史中。")); return false; }
    ProjectInfo info; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline, &info, &draft, &error)) { setError(error); return false; }
    const auto* sequence = selected(draft, baseline); SequenceEditHistory history;
    if (!sequence || !m_repository.editSequenceHistory(*sequence, &history, &error)) { setError(error); return false; }
    const auto* entry = sequenceHistoryEntry(history, entryId);
    if (!entry) { setError(QStringLiteral("所选剪辑历史不属于当前版本或已不存在。")); return false; }
    auto candidate = entry->sequence; candidate.revisionId = sequence->revisionId;
    return commitEditSequence(baseline, std::move(candidate), QStringLiteral("历史内容已恢复为新的编辑状态；恢复前内容仍可撤销找回。"), true);
}
QVariantMap ProjectController::compareEditSequenceHistory(const QVariantMap& baseline, const QString& entryId) const
{
    ProjectInfo info; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline, &info, &draft, &error)) return failure(error);
    const auto* sequence = selected(draft, baseline); SequenceEditHistory history;
    if (!sequence) return failure(QStringLiteral("请选择已有剪辑版本。"));
    if (!m_repository.editSequenceHistory(*sequence, &history, &error)) return failure(error);
    const auto* entry = sequenceHistoryEntry(history, entryId);
    if (!entry) return failure(QStringLiteral("所选历史不属于当前剪辑版本。"));
    return {{"ready", true}, {"changes", compareSequenceContents(*sequence, entry->sequence)},
        {"targetName", entry->summary}, {"entryId", entry->id}};
}
QVariantMap ProjectController::compareEditSequenceVersion(const QVariantMap& baseline, const QString& versionId) const
{
    ProjectInfo info; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline, &info, &draft, &error)) return failure(error);
    const auto* sequence = selected(draft, baseline);
    if (sequence) for (const auto& target : draft.editSequences)
        if (target.versionId == versionId && target.episodeId == sequence->episodeId && target.sequenceId == sequence->sequenceId)
            return {{"ready", true}, {"changes", compareSequenceContents(*sequence, target)}, {"targetName", target.name}};
    return failure(QStringLiteral("请选择同一序列和剧集内的剪辑版本进行比较。"));
}
} // 命名空间 sceneforge::project
