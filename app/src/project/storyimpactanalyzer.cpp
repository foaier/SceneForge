#include "storyimpactanalyzer.h"
#include "sceneimpactanalyzer.h"
#include "mediaimpactcontext.h"
#include "scenebiblereferences.h"
#include "scenescriptchanges.h"

#include <QHash>
#include <QSet>
#include <QUuid>
#include <algorithm>

namespace sceneforge::project {
namespace {

void appendChangedValues(const BibleItemDraft& previous,
                         const BibleItemDraft* current,
                         QStringList* terms)
{
    if (current == nullptr) {
        terms->append(previous.description);
        for (auto field = previous.details.cbegin(); field != previous.details.cend(); ++field) {
            terms->append(field.value().toString());
        }
        return;
    }
    if (previous.name != current->name) {
        terms->append(previous.name);
        terms->append(current->name);
    }
    if (previous.description != current->description) {
        terms->append(previous.description);
        terms->append(current->description);
    }
    QSet<QString> fields;
    for (auto field = previous.details.cbegin(); field != previous.details.cend(); ++field) {
        fields.insert(field.key());
    }
    for (auto field = current->details.cbegin(); field != current->details.cend(); ++field) {
        fields.insert(field.key());
    }
    for (const QString& field : fields) {
        const QString oldValue = previous.details.value(field).toString();
        const QString newValue = current->details.value(field).toString();
        if (oldValue != newValue) {
            terms->append(oldValue);
            terms->append(newValue);
        }
    }
}

QString changeSummary(const BibleItemDraft& previous, const BibleItemDraft* current)
{
    if (current == nullptr) {
        return QStringLiteral("设定已删除");
    }
    if (previous.certaintyStatus != current->certaintyStatus) {
        if (previous.certaintyStatus == QStringLiteral("provisional")
            && current->certaintyStatus == QStringLiteral("confirmed")) {
            return QStringLiteral("暂定设定已变为确定");
        }
        return QStringLiteral("设定确定性状态已变化");
    }
    if (previous.name != current->name) {
        return QStringLiteral("设定名称已变化");
    }
    return QStringLiteral("设定内容已变化");
}

QList<QString> matchTerms(const QStringList& values)
{
    QList<QString> result;
    QSet<QString> seen;
    for (const QString& value : values) {
        const QString term = value.trimmed();
        if (term.size() < 2 || seen.contains(term)) {
            continue;
        }
        seen.insert(term);
        result.append(term);
    }
    return result;
}

bool containsChangedValue(const QString& text, const QList<QString>& terms)
{
    for (const QString& term : terms) {
        if (text.contains(term, Qt::CaseInsensitive)) {
            return true;
        }
    }
    return false;
}

bool containsPreviousFieldValue(const QString& text,
                                const BibleItemDraft& previous,
                                const BibleItemDraft* current)
{
    if (current == nullptr) {
        return false;
    }
    const QString previousDescription = previous.description.trimmed();
    if (previousDescription.size() >= 2
        && previousDescription != current->description.trimmed()
        && text.contains(previousDescription, Qt::CaseInsensitive)) {
        return true;
    }
    for (auto field = previous.details.cbegin(); field != previous.details.cend(); ++field) {
        const QString oldValue = field.value().toString().trimmed();
        const QString newValue = current->details.value(field.key()).toString().trimmed();
        if (oldValue.size() >= 2 && oldValue != newValue
            && text.contains(oldValue, Qt::CaseInsensitive)) {
            return true;
        }
    }
    return false;
}

StoryImpactDraft baseImpact(const BibleItemDraft& source,
                            const QString& summary,
                            const QString& targetType)
{
    StoryImpactDraft impact;
    impact.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    impact.sourceItemId = source.id;
    impact.sourceItemName = source.name;
    impact.changeSummary = summary;
    impact.targetType = targetType;
    return impact;
}

QString scriptBlockImpactSummary(const ScriptBlockDraft& previous,
                                 const ScriptBlockDraft* current,
                                 const QString& targetName)
{
    if (current == nullptr) {
        return QStringLiteral("关联剧本段落已删除；%1待复核").arg(targetName);
    }
    if (previous.sortOrder != current->sortOrder) {
        return QStringLiteral("关联剧本段落顺序已变化；%1待复核").arg(targetName);
    }
    if (previous.sceneId != current->sceneId) {
        return QStringLiteral("关联剧本段落场次关联已变化；%1待复核").arg(targetName);
    }
    if (previous.blockType != current->blockType) {
        return QStringLiteral("关联剧本段落类型已变化；%1待复核").arg(targetName);
    }
    return QStringLiteral("关联剧本段落已修改；%1待复核").arg(targetName);
}

} // namespace

QList<StoryImpactDraft> StoryImpactAnalyzer::analyzeBibleChanges(
    const ProjectDraft& previous,
    const ProjectDraft& current)
{
    QList<StoryImpactDraft> impacts;
    QHash<QString, const BibleItemDraft*> currentItems;
    for (const BibleItemDraft& item : current.bibleItems) {
        currentItems.insert(item.id, &item);
    }

    for (const BibleItemDraft& oldItem : previous.bibleItems) {
        const qsizetype impactStart = impacts.size();
        const BibleItemDraft* newItem = currentItems.value(oldItem.id, nullptr);
        const bool changed = newItem == nullptr
                             || oldItem.name != newItem->name
                             || oldItem.description != newItem->description
                             || oldItem.certaintyStatus != newItem->certaintyStatus
                             || oldItem.details != newItem->details;
        if (!changed) {
            continue;
        }

        const QString summary = changeSummary(oldItem, newItem);
        QStringList terms{oldItem.name};
        if (newItem != nullptr) {
            terms.append(newItem->name);
        }
        appendChangedValues(oldItem, newItem, &terms);
        const QList<QString> searchableTerms = matchTerms(terms);
        QSet<QString> locatedEpisodes;

        for (const EpisodeDraft& episode : current.episodes) {
            for (const ScriptBlockDraft& block : episode.scriptBlocks) {
                if (!containsChangedValue(block.text, searchableTerms)) {
                    continue;
                }
                QString blockSummary = summary;
                if (containsPreviousFieldValue(block.text, oldItem, newItem)) {
                    blockSummary += QStringLiteral(
                        "；变更前的设定字段值仍出现在剧本中，可能与新设定不一致");
                }
                StoryImpactDraft impact = baseImpact(oldItem, summary,
                                                     QStringLiteral("script_block"));
                impact.changeSummary = blockSummary;
                impact.episodeId = episode.id;
                impact.episodeTitle = episode.title;
                impact.sceneId = block.sceneId.isNull()
                                     ? QStringLiteral("") : block.sceneId;
                impact.scriptBlockId = block.id;
                impact.blockType = block.blockType;
                impact.evidence = block.text;
                impact.assessmentStatus = QStringLiteral("located");
                for (const SceneDraft& scene : episode.scenes) {
                    if (scene.id == block.sceneId) {
                        impact.sceneTitle = scene.title;
                        break;
                    }
                }
                impacts.append(impact);
                locatedEpisodes.insert(episode.id);
            }
            for (const ShotDraft& shot : episode.shots) {
                if (!shot.bibleItemIds.contains(oldItem.id)) {
                    continue;
                }
                StoryImpactDraft impact = baseImpact(oldItem, summary,
                                                     QStringLiteral("shot"));
                impact.changeSummary += QStringLiteral("；关联镜头待复核");
                impact.episodeId = episode.id;
                impact.episodeTitle = episode.title;
                impact.sceneId = shot.sceneId;
                impact.shotId = shot.id;
                impact.shotTitle = shot.title;
                impact.evidence = shot.description;
                impact.assessmentStatus = QStringLiteral("located");
                appendLinkedMediaReviewContext(&impact, shot, current);
                for (const SceneDraft& scene : episode.scenes) {
                    if (scene.id == shot.sceneId) {
                        impact.sceneTitle = scene.title;
                        break;
                    }
                }
                impacts.append(impact);
                locatedEpisodes.insert(episode.id);
            }
            for (const VisualReferenceDraft& reference : episode.visualReferences) {
                if (!reference.bibleItemIds.contains(oldItem.id)) {
                    continue;
                }
                StoryImpactDraft impact = baseImpact(oldItem, summary,
                                                     QStringLiteral("visual_reference"));
                impact.changeSummary += QStringLiteral("；关联视觉参考待复核");
                impact.episodeId = episode.id;
                impact.episodeTitle = episode.title;
                impact.sceneId = reference.sceneId;
                impact.visualReferenceId = reference.id;
                impact.visualReferenceTitle = reference.title;
                impact.evidence = reference.description;
                impact.assessmentStatus = QStringLiteral("located");
                for (const SceneDraft& scene : episode.scenes) {
                    if (scene.id == reference.sceneId) {
                        impact.sceneTitle = scene.title;
                        break;
                    }
                }
                impacts.append(impact);
                locatedEpisodes.insert(episode.id);
            }
        }

        for (const auto& impact : sceneBibleChangeImpacts(previous, current, oldItem, newItem, summary)) {
            const auto existing = std::find_if(impacts.begin() + impactStart, impacts.end(), [&](const StoryImpactDraft& item) {
                if (item.targetType != impact.targetType || item.episodeId != impact.episodeId) return false;
                if (item.targetType == QStringLiteral("scene")) return item.sceneId == impact.sceneId;
                if (item.targetType == QStringLiteral("shot")) return item.shotId == impact.shotId;
                return item.visualReferenceId == impact.visualReferenceId;
            });
            if (existing == impacts.end()) impacts.append(impact);
            else {
                // 同一目标只显示一次，同时保留直接关联原文和场次上游的变更证据。
                if (!existing->evidence.isEmpty()) existing->evidence += QLatin1Char('\n');
                existing->evidence += impact.evidence;
            }
            locatedEpisodes.insert(impact.episodeId);
        }

        QSet<QString> linkedEpisodes;
        for (const EpisodeDraft& episode : previous.episodes) {
            if (episode.bibleItemIds.contains(oldItem.id)) {
                linkedEpisodes.insert(episode.id);
            }
        }
        for (const EpisodeDraft& episode : current.episodes) {
            if (episode.bibleItemIds.contains(oldItem.id)) {
                linkedEpisodes.insert(episode.id);
            }
        }
        for (const EpisodeDraft& episode : current.episodes) {
            if (!linkedEpisodes.contains(episode.id) || locatedEpisodes.contains(episode.id)) {
                continue;
            }
            StoryImpactDraft impact = baseImpact(oldItem, summary, QStringLiteral("episode"));
            impact.episodeId = episode.id;
            impact.episodeTitle = episode.title;
            impact.assessmentStatus = QStringLiteral("unassessed");
            impacts.append(impact);
        }

        if (impacts.size() == impactStart) {
            StoryImpactDraft impact = baseImpact(oldItem, summary,
                                                 QStringLiteral("unassessed"));
            impact.assessmentStatus = QStringLiteral("unassessed");
            impacts.append(impact);
        }

        StoryImpactDraft coverage = baseImpact(oldItem, summary,
                                               QStringLiteral("unsupported_asset"));
        coverage.assessmentStatus = QStringLiteral("unassessed");
        impacts.append(coverage);
    }

    QHash<QString, const ScriptBlockDraft*> currentBlocks;
    QHash<QString, const ScriptBlockDraft*> previousBlocks;
    for (const EpisodeDraft& episode : previous.episodes) {
        for (const ScriptBlockDraft& block : episode.scriptBlocks) {
            previousBlocks.insert(block.id, &block);
        }
    }
    for (const EpisodeDraft& episode : current.episodes) {
        for (const ScriptBlockDraft& block : episode.scriptBlocks) {
            currentBlocks.insert(block.id, &block);
        }
    }
    for (auto previousBlock = previousBlocks.cbegin(); previousBlock != previousBlocks.cend();
         ++previousBlock) {
        const ScriptBlockDraft& oldBlock = *previousBlock.value();
        const ScriptBlockDraft* newBlock = currentBlocks.value(previousBlock.key(), nullptr);
        if (newBlock != nullptr && oldBlock.text == newBlock->text
            && oldBlock.blockType == newBlock->blockType
            && oldBlock.sceneId == newBlock->sceneId
            && oldBlock.sortOrder == newBlock->sortOrder) {
            continue;
        }
        for (const EpisodeDraft& episode : current.episodes) {
            const auto previousEpisode = std::find_if(previous.episodes.cbegin(),
                previous.episodes.cend(), [&episode](const EpisodeDraft& candidate) {
                    return candidate.id == episode.id;
                });
            for (const ShotDraft& shot : episode.shots) {
                bool wasLinked = false;
                if (previousEpisode != previous.episodes.cend()) {
                    const auto previousShot = std::find_if(previousEpisode->shots.cbegin(),
                        previousEpisode->shots.cend(), [&shot](const ShotDraft& candidate) {
                            return candidate.id == shot.id;
                        });
                    wasLinked = previousShot != previousEpisode->shots.cend()
                                && previousShot->scriptBlockIds.contains(oldBlock.id);
                }
                const bool isLinked = shot.scriptBlockIds.contains(oldBlock.id);
                if (!wasLinked && !isLinked) {
                    continue;
                }
                StoryImpactDraft impact;
                impact.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
                impact.sourceItemId = oldBlock.id;
                impact.sourceItemName = QStringLiteral("剧本段落");
                impact.changeSummary = scriptBlockImpactSummary(
                    oldBlock, newBlock, QStringLiteral("镜头"));
                impact.targetType = QStringLiteral("shot");
                impact.episodeId = episode.id;
                impact.episodeTitle = episode.title;
                impact.sceneId = shot.sceneId;
                impact.shotId = shot.id;
                impact.shotTitle = shot.title;
                impact.evidence = newBlock == nullptr ? oldBlock.text : newBlock->text;
                impact.assessmentStatus = QStringLiteral("located");
                appendLinkedMediaReviewContext(&impact, shot, current);
                for (const SceneDraft& scene : episode.scenes) {
                    if (scene.id == shot.sceneId) {
                        impact.sceneTitle = scene.title;
                        break;
                    }
                }
                impacts.append(impact);
            }

            QSet<QString> affectedReferenceIds;
            for (const VisualReferenceDraft& reference : episode.visualReferences) {
                bool wasLinked = false;
                if (previousEpisode != previous.episodes.cend()) {
                    const auto previousReference = std::find_if(
                        previousEpisode->visualReferences.cbegin(),
                        previousEpisode->visualReferences.cend(),
                        [&reference](const VisualReferenceDraft& candidate) {
                            return candidate.id == reference.id;
                        });
                    wasLinked = previousReference != previousEpisode->visualReferences.cend()
                        && (previousReference->sceneId == oldBlock.sceneId
                            || std::any_of(previousReference->shotIds.cbegin(),
                                previousReference->shotIds.cend(),
                                [&previousEpisode, &oldBlock](const QString& shotId) {
                                    const auto shot = std::find_if(previousEpisode->shots.cbegin(),
                                        previousEpisode->shots.cend(),
                                        [&shotId](const ShotDraft& candidate) {
                                            return candidate.id == shotId;
                                        });
                                    return shot != previousEpisode->shots.cend()
                                           && shot->scriptBlockIds.contains(oldBlock.id);
                                }));
                }
                const bool isLinked = (newBlock != nullptr
                                       && reference.sceneId == newBlock->sceneId)
                    || (newBlock != nullptr
                        && std::any_of(reference.shotIds.cbegin(), reference.shotIds.cend(),
                            [&episode, &oldBlock](const QString& shotId) {
                                const auto shot = std::find_if(episode.shots.cbegin(),
                                    episode.shots.cend(), [&shotId](const ShotDraft& candidate) {
                                        return candidate.id == shotId;
                                    });
                                return shot != episode.shots.cend()
                                       && shot->scriptBlockIds.contains(oldBlock.id);
                            }));
                if ((!wasLinked && !isLinked) || affectedReferenceIds.contains(reference.id)) {
                    continue;
                }
                affectedReferenceIds.insert(reference.id);
                StoryImpactDraft impact;
                impact.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
                impact.sourceItemId = oldBlock.id;
                impact.sourceItemName = QStringLiteral("剧本段落");
                impact.changeSummary = scriptBlockImpactSummary(
                    oldBlock, newBlock, QStringLiteral("视觉参考"));
                impact.targetType = QStringLiteral("visual_reference");
                impact.episodeId = episode.id;
                impact.episodeTitle = episode.title;
                impact.sceneId = reference.sceneId;
                impact.visualReferenceId = reference.id;
                impact.visualReferenceTitle = reference.title;
                impact.evidence = reference.description;
                impact.assessmentStatus = QStringLiteral("located");
                for (const SceneDraft& scene : episode.scenes) {
                    if (scene.id == reference.sceneId) {
                        impact.sceneTitle = scene.title;
                        break;
                    }
                }
                impacts.append(impact);
            }
        }
    }

    // 镜头设计与顺序变动只产生关联复核提示，不重写现有参考内容。
    for (const auto& oldEpisode : previous.episodes) {
        const auto episode = std::find_if(current.episodes.begin(), current.episodes.end(), [&](const EpisodeDraft& item) {
            return item.id == oldEpisode.id;
        });
        if (episode == current.episodes.end()) continue;
        for (const auto& oldShot : oldEpisode.shots) {
            const auto shot = std::find_if(episode->shots.begin(), episode->shots.end(), [&](const ShotDraft& item) {
                return item.id == oldShot.id;
            });
            if (shot != episode->shots.end() && shot->description == oldShot.description
                && shot->design == oldShot.design && shot->sceneId == oldShot.sceneId
                && shot->sortOrder == oldShot.sortOrder) continue;
            const ShotDraft& mediaShot = shot == episode->shots.end() ? oldShot : *shot;
            const ProjectDraft& mediaProject = shot == episode->shots.end() ? previous : current;
            if (!mediaShot.mediaAssets.isEmpty()) {
                StoryImpactDraft mediaImpact;
                mediaImpact.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
                mediaImpact.sourceItemId = oldShot.id;
                mediaImpact.sourceItemName = oldShot.title;
                mediaImpact.changeSummary = shot == episode->shots.end()
                    ? QStringLiteral("关联镜头已删除，请确认视频、声音或字幕素材是否还需保留。")
                    : QStringLiteral("镜头画面、设计或显示顺序已变化，请复核关联媒体素材。");
                mediaImpact.targetType = QStringLiteral("shot");
                mediaImpact.episodeId = episode->id;
                mediaImpact.episodeTitle = episode->title;
                mediaImpact.sceneId = mediaShot.sceneId;
                mediaImpact.shotId = oldShot.id;
                mediaImpact.shotTitle = oldShot.title;
                mediaImpact.evidence = oldShot.description;
                if (shot != episode->shots.end()
                    && shot->description != oldShot.description) {
                    mediaImpact.evidence += QStringLiteral("\n变更后：") + shot->description;
                }
                appendLinkedMediaReviewContext(&mediaImpact, mediaShot, mediaProject);
                mediaImpact.assessmentStatus = QStringLiteral("located");
                impacts.append(mediaImpact);
            }
            for (const auto& reference : episode->visualReferences) {
                const auto oldReference = std::find_if(oldEpisode.visualReferences.begin(), oldEpisode.visualReferences.end(),
                    [&](const VisualReferenceDraft& item) { return item.id == reference.id; });
                if (!reference.shotIds.contains(oldShot.id)
                    && (oldReference == oldEpisode.visualReferences.end() || !oldReference->shotIds.contains(oldShot.id))) continue;
                StoryImpactDraft impact;
                impact.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
                impact.sourceItemId = oldShot.id;
                impact.sourceItemName = oldShot.title;
                impact.changeSummary = shot == episode->shots.end()
                    ? QStringLiteral("关联镜头已删除，请复核视觉参考的用途。")
                    : (oldShot.design.visualToneDeviation != shot->design.visualToneDeviation
                        || oldShot.design.visualToneDeviationReason != shot->design.visualToneDeviationReason)
                        ? QStringLiteral("关联镜头的视觉基调偏离标注或理由已变化，请复核视觉参考。")
                        : QStringLiteral("关联镜头的画面、设计字段或显示顺序已变化，请复核视觉参考。");
                impact.targetType = QStringLiteral("visual_reference");
                impact.episodeId = episode->id;
                impact.episodeTitle = episode->title;
                impact.sceneId = reference.sceneId;
                impact.shotId = oldShot.id;
                impact.shotTitle = oldShot.title;
                impact.visualReferenceId = reference.id;
                impact.visualReferenceTitle = reference.title;
                impact.evidence = reference.description;
                if (shot != episode->shots.end()
                    && shot->design.visualToneDeviation == QStringLiteral("intentional")) {
                    if (!impact.evidence.isEmpty()) impact.evidence += QLatin1Char('\n');
                    impact.evidence += QStringLiteral("镜头有意偏离视觉基调：")
                        + shot->design.visualToneDeviationReason;
                }
                impact.assessmentStatus = QStringLiteral("located");
                const auto scene = std::find_if(episode->scenes.begin(), episode->scenes.end(), [&](const SceneDraft& item) {
                    return item.id == reference.sceneId;
                });
                if (scene != episode->scenes.end()) impact.sceneTitle = scene->title;
                impacts.append(impact);
            }
        }
    }

    impacts.append(sceneBreakdownImpacts(previous, current));
    impacts.append(sceneScriptChangeImpacts(previous, current));
    return impacts;
}

} // 命名空间 sceneforge::project
