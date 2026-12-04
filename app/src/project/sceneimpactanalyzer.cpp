#include "sceneimpactanalyzer.h"
#include "mediaimpactcontext.h"

#include <QSet>
#include <QUuid>
#include <algorithm>

namespace sceneforge::project {

QList<StoryImpactDraft> sceneBreakdownImpacts(const ProjectDraft& previous, const ProjectDraft& current)
{
    QList<StoryImpactDraft> result;
    for (const auto& episode : current.episodes) {
        const auto oldEpisode = std::find_if(previous.episodes.cbegin(), previous.episodes.cend(),
            [&](const EpisodeDraft& item) { return item.id == episode.id; });
        if (oldEpisode == previous.episodes.cend()) continue;
        for (const auto& scene : episode.scenes) {
            const auto oldScene = std::find_if(oldEpisode->scenes.cbegin(), oldEpisode->scenes.cend(),
                [&](const SceneDraft& item) { return item.id == scene.id; });
            if (oldScene == oldEpisode->scenes.cend()
                || (oldScene->breakdown == scene.breakdown && oldScene->bibleItemIds == scene.bibleItemIds)) continue;
            const auto base = [&] {
                StoryImpactDraft impact;
                impact.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
                impact.sourceItemId = scene.id;
                impact.sourceItemName = QStringLiteral("场次：") + scene.title;
                impact.changeSummary = QStringLiteral("场次“%1”的信息已变化，请核对关联内容；当前内容保持不变。").arg(scene.title);
                impact.episodeId = episode.id;
                impact.episodeTitle = episode.title;
                impact.sceneId = scene.id;
                impact.sceneTitle = scene.title;
                impact.evidence = sceneBreakdownDifference(oldScene->breakdown, scene.breakdown);
                if (oldScene->bibleItemIds != scene.bibleItemIds) {
                    const auto names = [](const QStringList& ids, const ProjectDraft& project) {
                        QStringList result;
                        for (const auto& id : ids) {
                            for (const auto& item : project.bibleItems) {
                                if (item.id != id) continue;
                                const auto type = item.itemType == QStringLiteral("character") ? QStringLiteral("角色")
                                    : item.itemType == QStringLiteral("location") ? QStringLiteral("地点") : QStringLiteral("道具");
                                result.append(type + QStringLiteral("：") + item.name);
                            }
                        }
                        return result.isEmpty() ? QStringLiteral("未关联") : result.join(QStringLiteral("、"));
                    };
                    if (!impact.evidence.isEmpty()) impact.evidence += QLatin1Char('\n');
                    impact.evidence += QStringLiteral("场次设定关联：%1 → %2").arg(
                        names(oldScene->bibleItemIds, previous), names(scene.bibleItemIds, current));
                }
                impact.assessmentStatus = QStringLiteral("located");
                return impact;
            };
            const auto setTargetScene = [&](StoryImpactDraft& impact, const QString& sceneId) {
                impact.sceneId = sceneId;
                impact.sceneTitle.clear();
                for (const auto& target : episode.scenes) {
                    if (target.id == sceneId) impact.sceneTitle = target.title;
                }
            };
            // 同时查看修改前后的关联；移到别场的内容仍需复核旧场次变化。
            QSet<QString> affectedShots;
            for (const auto& shot : oldEpisode->shots) if (shot.sceneId == scene.id) affectedShots.insert(shot.id);
            for (const auto& shot : episode.shots) if (shot.sceneId == scene.id) affectedShots.insert(shot.id);
            for (const QString& shotId : affectedShots) {
                const auto currentShot = std::find_if(episode.shots.cbegin(), episode.shots.cend(),
                    [&shotId](const ShotDraft& item) { return item.id == shotId; });
                const auto previousShot = std::find_if(oldEpisode->shots.cbegin(), oldEpisode->shots.cend(),
                    [&shotId](const ShotDraft& item) { return item.id == shotId; });
                const bool shotStillExists = currentShot != episode.shots.cend();
                if (!shotStillExists && previousShot == oldEpisode->shots.cend()) continue;
                const ShotDraft& shot = shotStillExists ? *currentShot : *previousShot;
                auto impact = base();
                impact.targetType = QStringLiteral("shot");
                impact.shotId = shot.id;
                impact.shotTitle = shot.title;
                setTargetScene(impact, shot.sceneId);
                appendLinkedMediaReviewContext(&impact, shot,
                    shotStillExists ? current : previous);
                result.append(impact);
            }
            const auto isLinked = [&](const VisualReferenceDraft& reference) {
                return reference.sceneId == scene.id || std::any_of(reference.shotIds.cbegin(), reference.shotIds.cend(),
                    [&](const QString& id) { return affectedShots.contains(id); });
            };
            QSet<QString> affectedReferences;
            for (const auto& reference : oldEpisode->visualReferences) {
                if (isLinked(reference)) affectedReferences.insert(reference.id);
            }
            for (const auto& reference : episode.visualReferences) {
                if (!isLinked(reference) && !affectedReferences.contains(reference.id)) continue;
                auto impact = base();
                impact.targetType = QStringLiteral("visual_reference");
                impact.visualReferenceId = reference.id;
                impact.visualReferenceTitle = reference.title;
                setTargetScene(impact, reference.sceneId);
                result.append(impact);
            }
        }
    }
    return result;
}
} // 命名空间 sceneforge::project
