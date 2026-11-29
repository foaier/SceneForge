#include "storyimpactanalyzer.h"

#include <QHash>
#include <QSet>
#include <QUuid>

namespace sceneforge::project {
namespace {

void appendChangedValues(const BibleItemDraft& previous,
                         const BibleItemDraft* current,
                         QStringList* terms)
{
    if (current == nullptr) {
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

bool containsPreviousDetailValue(const QString& text,
                                 const BibleItemDraft& previous,
                                 const BibleItemDraft* current)
{
    if (current == nullptr) {
        return false;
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
                if (containsPreviousDetailValue(block.text, oldItem, newItem)) {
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
            && oldBlock.sceneId == newBlock->sceneId) {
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
                impact.changeSummary = newBlock == nullptr
                    ? QStringLiteral("关联剧本段落已删除；镜头待复核")
                    : QStringLiteral("关联剧本段落已修改；镜头待复核");
                impact.targetType = QStringLiteral("shot");
                impact.episodeId = episode.id;
                impact.episodeTitle = episode.title;
                impact.sceneId = shot.sceneId;
                impact.shotId = shot.id;
                impact.shotTitle = shot.title;
                impact.evidence = newBlock == nullptr ? oldBlock.text : newBlock->text;
                impact.assessmentStatus = QStringLiteral("located");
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
                impact.changeSummary = newBlock == nullptr
                    ? QStringLiteral("关联剧本段落已删除；视觉参考待复核")
                    : QStringLiteral("关联剧本段落已修改；视觉参考待复核");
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

    return impacts;
}

} // 命名空间 sceneforge::project
