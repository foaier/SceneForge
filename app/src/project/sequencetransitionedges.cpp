#include "sequencetransitionedges.h"
#include "sequencevideotransitionplan.h"

namespace sceneforge::project {
void remapSequenceTransitionEdges(EditSequenceDraft* sequence, const QString& previous,
    const QString& first, const QString& last, QStringList* notices)
{
    if (!sequence || !notices) return;
    const auto removed = sequence->videoTransitions.removeIf([&](const auto& value) {
        return (value.rightClipId == previous && first.isEmpty()) || (value.leftClipId == previous && last.isEmpty());
    });
    for (auto& value : sequence->videoTransitions) {
        if (value.rightClipId == previous) value.rightClipId = first;
        if (value.leftClipId == previous) value.leftClipId = last;
    }
    if (removed) notices->append(QStringLiteral("被覆盖或删除的片段边缘包含 %1 项转场／淡入淡出，本次一并移除；可整体撤销恢复。").arg(removed));
}
void appendSequenceTransitionNotices(const EditSequenceDraft& sequence, QStringList* notices)
{
    if (!notices) return;
    QList<ResolvedVideoTransition> resolved; QString error;
    if (!resolveSequenceActiveTransitions(sequence, &resolved, &error))
        notices->append(QStringLiteral("编辑后画面转场需处理，播放前请修复或关闭：%1").arg(error));
}
}
