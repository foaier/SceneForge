#include "projectcontroller.h"
#include "storystructureedit.h"

#include <QJsonObject>

namespace sceneforge::project {
QVariantMap ProjectController::storyStructureSnapshot() const
{
    if (!selectedEpisode()) return {};
    return {{"projectId", currentProjectId()}, {"episodeId", currentEpisodeId()},
        {"revision", QString::number(m_structureRevision)}, {"scenes", scenes()},
        {"blocks", scriptBlocks()}, {"episodes", episodes()}, {"shots", shots()}, {"references", visualReferences()}};
}

QVariantMap ProjectController::previewStoryStructure(const QVariantMap& baseline,
    const QString& operation, const QString& targetId, const QString& boundaryId)
{
    if (!ensureNoPackageTask()) return {};
    const auto current = storyStructureSnapshot();
    if (current.isEmpty() || QJsonObject::fromVariantMap(current) != QJsonObject::fromVariantMap(baseline)) {
        setError(QStringLiteral("作品或结构已变化，请重新打开拆分合并窗口。"));
        return {};
    }
    if (operation.endsWith(QStringLiteral("episode")) && currentProjectType() != QStringLiteral("series")) {
        setError(QStringLiteral("剧集拆分合并仅适用于多集作品。"));
        return {};
    }
    auto candidate = m_draft;
    QString summary, error;
    if (!editStoryStructure(&candidate, operation, currentEpisodeId(), targetId, boundaryId, &summary, &error)) {
        setError(error);
        return {};
    }
    clearError();
    return {{"summary", summary}, {"episodeCount", candidate.episodes.size()}};
}

bool ProjectController::applyStoryStructure(const QVariantMap& baseline,
    const QString& operation, const QString& targetId, const QString& boundaryId)
{
    if (previewStoryStructure(baseline, operation, targetId, boundaryId).isEmpty()) return false;
    auto candidate = m_draft;
    QString summary, error;
    if (!editStoryStructure(&candidate, operation, currentEpisodeId(), targetId, boundaryId, &summary, &error)) {
        setError(error);
        return false;
    }
    // 先保存候选，失败不改变当前内存草稿，也不把失败操作放入自动保存队列。
    QHash<QString, QString> mergedEpisodes;
    if (operation == QStringLiteral("merge_episode")) {
        const auto list = episodes();
        for (qsizetype i = 0; i + 1 < list.size(); ++i)
            if (list[i].toMap().value("id") == currentEpisodeId())
                mergedEpisodes.insert(list[i + 1].toMap().value("id").toString(), currentEpisodeId());
    }
    QHash<QString, QString> mergedTargets;
    if (operation == QStringLiteral("merge_scene") || operation == QStringLiteral("merge_shot")) {
        const auto list = operation == QStringLiteral("merge_scene") ? scenes() : shots();
        for (qsizetype i = 0; i + 1 < list.size(); ++i)
            if (list[i].toMap().value("id") == targetId)
                mergedTargets.insert(list[i + 1].toMap().value("id").toString(), targetId);
    }
    if (!m_repository.saveDraft(candidate, &error, mergedEpisodes, mergedTargets)) {
        setError(error);
        return false;
    }
    m_draft = std::move(candidate);
    ++m_structureRevision;
    markSaved();
    emit draftChanged();
    emit episodeChanged();
    refreshHistory();
    refreshStoryImpacts();
    setOperationMessage(QStringLiteral("结构调整已保存，请复核场次信息与目标时长。"));
    return true;
}
} // 命名空间 sceneforge::project
