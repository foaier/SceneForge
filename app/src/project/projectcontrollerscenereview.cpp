#include "projectcontroller.h"

#include <QJsonObject>
#include <algorithm>

namespace sceneforge::project {

QVariantMap ProjectController::sceneImpactSnapshot(const QString& impactId) const
{
    const auto finding = std::find_if(m_storyImpacts.cbegin(), m_storyImpacts.cend(), [&](const QVariant& value) {
        return value.toMap().value(QStringLiteral("id")).toString() == impactId;
    });
    if (finding == m_storyImpacts.cend()) return {};
    const auto impact = finding->toMap();
    if (impact.value(QStringLiteral("targetType")) != QStringLiteral("scene")
        || impact.value(QStringLiteral("episodeId")) != currentEpisodeId()) return {};
    const auto context = sceneDetailsSnapshot(impact.value(QStringLiteral("sceneId")).toString());
    if (context.isEmpty()) return {};
    QVariantList changes;
    for (const auto& value : m_storyImpacts) {
        const auto item = value.toMap();
        if (item.value(QStringLiteral("targetType")) == QStringLiteral("scene")
            && item.value(QStringLiteral("episodeId")) == impact.value(QStringLiteral("episodeId"))
            && item.value(QStringLiteral("sceneId")) == impact.value(QStringLiteral("sceneId"))) changes.append(item);
    }
    return {{"context", context}, {"impact", impact}, {"sceneChanges", changes}};
}

bool ProjectController::canReviewSceneImpact(const QString& impactId)
{
    for (const auto& value : m_storyImpacts) {
        const auto item = value.toMap();
        if (item.value(QStringLiteral("id")) != impactId || item.value(QStringLiteral("targetType")) != QStringLiteral("scene")) continue;
        const bool exists = std::any_of(m_draft.episodes.cbegin(), m_draft.episodes.cend(), [&](const EpisodeDraft& episode) {
            return episode.id == item.value(QStringLiteral("episodeId")) && std::any_of(episode.scenes.cbegin(), episode.scenes.cend(),
                [&](const SceneDraft& scene) { return scene.id == item.value(QStringLiteral("sceneId")); });
        });
        if (m_saveState != SaveState::Saved || !exists) {
            setError(QStringLiteral("请先保存当前修改并确认场次仍然存在，再复核这项变化。"));
            return false;
        }
    }
    return true;
}

bool ProjectController::keepSceneImpactValues(const QVariantMap& baseline)
{
    const auto id = baseline.value(QStringLiteral("impact")).toMap().value(QStringLiteral("id")).toString();
    const auto current = sceneImpactSnapshot(id);
    // 先保存所有变更以生成新依据；旧窗口不能把尚未记录的新变化一起复核。
    if (m_saveState != SaveState::Saved || current.isEmpty()
        || QJsonObject::fromVariantMap(current) != QJsonObject::fromVariantMap(baseline)
        || current.value(QStringLiteral("impact")).toMap().value(QStringLiteral("reviewStatus")) != QStringLiteral("open")) {
        setError(QStringLiteral("作品、场次、剧本、设定或复核状态已变化，或修改尚未保存；请保存后重新打开场次复核。"));
        return false;
    }
    QString error;
    if (!m_repository.setStoryImpactReview(id, QStringLiteral("reviewed"), {}, &error)) {
        setError(error);
        return false;
    }
    clearError();
    refreshStoryImpacts();
    return true;
}
} // 命名空间 sceneforge::project
