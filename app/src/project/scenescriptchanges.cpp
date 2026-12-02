#include "scenescriptchanges.h"

#include <QHash>
#include <QUuid>
#include <algorithm>

namespace sceneforge::project {
namespace {
QList<const ScriptBlockDraft*> sceneBlocks(const EpisodeDraft& episode, const QString& sceneId)
{
    QList<const ScriptBlockDraft*> blocks;
    for (const auto& block : episode.scriptBlocks) if (block.sceneId == sceneId) blocks.append(&block);
    std::stable_sort(blocks.begin(), blocks.end(), [](const auto* a, const auto* b) { return a->sortOrder < b->sortOrder; });
    return blocks;
}

QString blockText(const ScriptBlockDraft& block, qsizetype position)
{
    static const QHash<QString, QString> labels{
        {"unstructured_text", QStringLiteral("自由文本")}, {"scene_heading", QStringLiteral("场景标题")},
        {"scene_description", QStringLiteral("场景描述")}, {"action", QStringLiteral("动作")},
        {"character", QStringLiteral("角色")}, {"dialogue", QStringLiteral("对白")},
        {"parenthetical", QStringLiteral("括号提示")}, {"narration", QStringLiteral("旁白")},
        {"voice_over", QStringLiteral("画外音")}, {"sound_effect", QStringLiteral("音效")},
        {"music", QStringLiteral("音乐")}, {"transition", QStringLiteral("转场")}};
    return QStringLiteral("本场第 %1 段 · %2\n%3").arg(position + 1)
        .arg(labels.value(block.blockType, block.blockType), block.text.isEmpty() ? QStringLiteral("（空文本）") : block.text);
}

QString differences(const EpisodeDraft& previous, const EpisodeDraft& current, const QString& sceneId)
{
    const auto before = sceneBlocks(previous, sceneId);
    const auto after = sceneBlocks(current, sceneId);
    QHash<QString, qsizetype> oldPositions;
    QHash<QString, qsizetype> newPositions;
    for (qsizetype i = 0; i < before.size(); ++i) oldPositions.insert(before[i]->id, i);
    for (qsizetype i = 0; i < after.size(); ++i) newPositions.insert(after[i]->id, i);
    QStringList changes;
    for (qsizetype i = 0; i < before.size(); ++i) {
        const auto& block = *before[i];
        if (!newPositions.contains(block.id)) {
            changes.append(QStringLiteral("移出或删除段落\n变更前：%1\n变更后：本场不再关联此段落。").arg(blockText(block, i)));
            continue;
        }
        const auto j = newPositions.value(block.id);
        const auto& replacement = *after[j];
        if (block.text == replacement.text && block.blockType == replacement.blockType && i == j) continue;
        changes.append(QStringLiteral("正文、类型或场内顺序变化\n变更前：%1\n变更后：%2")
            .arg(blockText(block, i), blockText(replacement, j)));
    }
    for (qsizetype i = 0; i < after.size(); ++i) {
        if (oldPositions.contains(after[i]->id)) continue;
        changes.append(QStringLiteral("新增或移入段落\n变更前：本场未关联此段落。\n变更后：%1").arg(blockText(*after[i], i)));
    }
    return changes.join(QStringLiteral("\n\n"));
}
} // 匿名命名空间

QList<StoryImpactDraft> sceneScriptChangeImpacts(const ProjectDraft& previous, const ProjectDraft& current)
{
    QList<StoryImpactDraft> result;
    for (const auto& episode : current.episodes) {
        const auto oldEpisode = std::find_if(previous.episodes.cbegin(), previous.episodes.cend(),
            [&](const EpisodeDraft& item) { return item.id == episode.id; });
        if (oldEpisode == previous.episodes.cend()) continue;
        for (const auto& scene : episode.scenes) {
            // 新建/复制场次尚无旧信息依据；删除的场次也不再要求复核。
            if (std::none_of(oldEpisode->scenes.cbegin(), oldEpisode->scenes.cend(),
                [&](const SceneDraft& item) { return item.id == scene.id; })) continue;
            const auto evidence = differences(*oldEpisode, episode, scene.id);
            if (evidence.isEmpty()) continue;
            StoryImpactDraft impact;
            impact.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            impact.sourceItemId = scene.id;
            impact.sourceItemName = QStringLiteral("场次关联剧本");
            impact.changeSummary = QStringLiteral("本场关联剧本已变化，场次信息可能过期；请核对后手工调整或保留当前值。");
            impact.targetType = QStringLiteral("scene");
            impact.episodeId = episode.id;
            impact.episodeTitle = episode.title;
            impact.sceneId = scene.id;
            impact.sceneTitle = scene.title;
            impact.evidence = evidence;
            impact.assessmentStatus = QStringLiteral("located");
            result.append(impact);
        }
    }
    return result;
}
} // 命名空间 sceneforge::project
