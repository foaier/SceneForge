#include "editsequencestructure.h"
#include "storystructureedit.h"

#include <QSet>
#include <QUuid>
#include <algorithm>
#include <cmath>

namespace sceneforge::project {
namespace {
QString identity() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
template<class T> void renumber(QList<T>& items)
{
    for (qsizetype i = 0; i < items.size(); ++i) items[i].sortOrder = static_cast<int>(i);
}
QString joined(const QString& left, const QString& right)
{
    if (left.isEmpty()) return right;
    if (right.isEmpty() || right == left) return left;
    return left + QStringLiteral("\n") + right;
}
void finish(EpisodeDraft& episode)
{
    if (episode.scriptBlocks.isEmpty()) {
        ScriptBlockDraft empty;
        empty.id = identity();
        episode.scriptBlocks.append(empty);
    }
    renumber(episode.scenes);
    renumber(episode.scriptBlocks);
    renumber(episode.shots);
    QStringList lines;
    for (const auto& block : episode.scriptBlocks) lines.append(block.text);
    episode.scriptText = lines.join(QLatin1Char('\n'));
    if (episode.scriptText.isNull()) episode.scriptText = QStringLiteral("");
    episode.contentStatus = QStringLiteral("draft");
}
void mergeBrief(CreativeBrief& first, const CreativeBrief& second)
{
    // 保留两集不同的描述，时长与语言存在差异时也显式保留供人工整理。
    for (auto field : {&CreativeBrief::description, &CreativeBrief::storySynopsis,
             &CreativeBrief::genre, &CreativeBrief::theme, &CreativeBrief::centralConflict,
             &CreativeBrief::characterRelationships, &CreativeBrief::endingDirection,
             &CreativeBrief::episodeOutline, &CreativeBrief::sceneOutline,
             &CreativeBrief::targetAudience, &CreativeBrief::tone, &CreativeBrief::targetDuration,
             &CreativeBrief::language, &CreativeBrief::platformDirection,
             &CreativeBrief::requiredElements, &CreativeBrief::forbiddenElements}) {
        first.*field = joined(first.*field, second.*field);
    }
}
bool linksWithin(const EpisodeDraft& episode)
{
    QSet<QString> blocks, shots;
    for (const auto& block : episode.scriptBlocks) blocks.insert(block.id);
    for (const auto& shot : episode.shots) shots.insert(shot.id);
    for (const auto& shot : episode.shots)
        for (const auto& id : shot.scriptBlockIds) if (!blocks.contains(id)) return false;
    for (const auto& reference : episode.visualReferences)
        for (const auto& id : reference.shotIds) if (!shots.contains(id)) return false;
    return true;
}
} // 匿名命名空间

bool editStoryStructure(ProjectDraft* draft, const QString& operation,
                        const QString& episodeId, const QString& targetId,
                        const QString& boundaryId, QString* summary, QString* error)
{
    const auto fail = [&](const QString& message) { *error = message; return false; };
    auto ep = std::find_if(draft->episodes.begin(), draft->episodes.end(),
        [&](const auto& item) { return item.id == episodeId; });
    if (ep == draft->episodes.end()) return fail(QStringLiteral("所选剧集不存在。"));
    if (operation.endsWith(QStringLiteral("_shot"))) {
        auto shot = std::find_if(ep->shots.begin(), ep->shots.end(), [&](const auto& item) { return item.id == targetId; });
        if (shot == ep->shots.end()) return fail(QStringLiteral("镜头不存在。"));
        const auto index = std::distance(ep->shots.begin(), shot);
        if (operation == QStringLiteral("copy_shot") || operation == QStringLiteral("split_shot")) {
            auto copy = *shot;
            copy.workflowStatus = QStringLiteral("to_design");
            copy.id = identity();
            regenerateShotDesignCandidateIds(&copy);
            copy.title += operation == QStringLiteral("copy_shot") ? QStringLiteral("（副本）") : QStringLiteral("（后半镜头）");
            copy.contentStatus = QStringLiteral("draft");
            if (operation == QStringLiteral("split_shot")) {
                bool valid = false;
                const auto duration = boundaryId.toDouble(&valid);
                if (!valid || !std::isfinite(duration) || duration <= 0 || duration >= shot->design.durationSeconds)
                    return fail(QStringLiteral("拆分点须大于 0 且小于镜头预计时长；请先设置时长。"));
                // 计划拆点不是实测媒体边界，声音保留原位置并要求复核。
                for (auto& cue : draft->soundCues) if (cue.shotId == targetId) cue.positionUnresolved = true;
                for (auto& line : draft->dialogueLines) for (auto& audio : line.audioCandidates)
                    if (audio.shotId == targetId) audio.positionUnresolved = true;
                copy.design.durationSeconds -= duration;
                shot->design.durationSeconds = duration;
                for (auto& candidate : shot->designCandidates)
                    if (candidate.status == QStringLiteral("accepted"))
                        candidate.status = QStringLiteral("candidate");
                shot->workflowStatus = QStringLiteral("to_design");
                shot->contentStatus = QStringLiteral("draft");
            }
            for (auto& ref : ep->visualReferences) if (ref.shotIds.contains(targetId)) ref.shotIds.append(copy.id);
            ep->shots.insert(index + 1, copy);
            *summary = QStringLiteral("复制镜头描述、设计及剧本/设定依据，并让已引用的视觉参考关联新镜头。新镜头为草稿，需要分别调整画面。拆分按填写秒数分配计划时长，图片原件不改动。");
        } else if (operation == QStringLiteral("merge_shot")) {
            if (index + 1 >= ep->shots.size() || ep->shots[index + 1].sceneId != shot->sceneId)
                return fail(QStringLiteral("只能合并同一场次中相邻的镜头。"));
            const auto second = ep->shots[index + 1];
            if (shot->designCandidates.size() + second.designCandidates.size() > 50)
                return fail(QStringLiteral("合并后的镜头会超过 50 个设计候选上限，请先整理候选。"));
            shot->title = joined(shot->title, second.title).replace('\n', " / ");
            shot->description = joined(shot->description, second.description);
            for (auto field : {&ShotDesign::shotSize, &ShotDesign::composition, &ShotDesign::cameraAngle,
                 &ShotDesign::cameraMovement, &ShotDesign::subject, &ShotDesign::action, &ShotDesign::emotion, &ShotDesign::soundNotes})
                shot->design.*field = joined(shot->design.*field, second.design.*field);
            shot->design.durationSeconds = shot->design.durationSeconds > 0 && second.design.durationSeconds > 0
                ? shot->design.durationSeconds + second.design.durationSeconds : 0;
            shot->scriptBlockIds.append(second.scriptBlockIds); shot->scriptBlockIds.removeDuplicates();
            shot->bibleItemIds.append(second.bibleItemIds); shot->bibleItemIds.removeDuplicates();
            for (const ShotMediaLinkDraft& link : second.mediaAssets) {
                const auto currentLink = std::find_if(shot->mediaAssets.begin(),
                    shot->mediaAssets.end(), [&link](const ShotMediaLinkDraft& candidate) {
                        return candidate.assetId == link.assetId;
                    });
                if (currentLink == shot->mediaAssets.end()) {
                    ShotMediaLinkDraft mergedLink = link;
                    mergedLink.sortOrder = static_cast<int>(shot->mediaAssets.size());
                    shot->mediaAssets.append(mergedLink);
                }
            }
            for (auto& candidate : shot->designCandidates)
                if (candidate.status == QStringLiteral("accepted"))
                    candidate.status = QStringLiteral("candidate");
            for (auto candidate : second.designCandidates) {
                candidate.id = identity();
                candidate.title = QStringLiteral("合并前下一镜头：") + candidate.title;
                candidate.status = QStringLiteral("candidate");
                shot->designCandidates.append(candidate);
            }
            shot->contentStatus = QStringLiteral("draft");
            shot->workflowStatus = QStringLiteral("to_design");
            for (auto& ref : ep->visualReferences) {
                for (auto& id : ref.shotIds) if (id == second.id) id = targetId;
                ref.shotIds.removeDuplicates();
            }
            for (auto& cue : draft->soundCues) if (cue.shotId == second.id) {
                cue.shotId = targetId; cue.positionUnresolved = true;
            }
            for (auto& line : draft->dialogueLines) for (auto& audio : line.audioCandidates)
                if (audio.shotId == second.id) { audio.shotId = targetId; audio.positionUnresolved = true; }
            ep->shots.removeAt(index + 1);
            *summary = QStringLiteral("将下一镜头合入当前镜头，不同描述/设计字段并列保留，段落、设定和不同媒体素材关联合并去重，视觉参考改指当前镜头。相同素材保留当前镜头的用途。两个时长均明确时相加，否则待决定。合并后需重新调整和确认。");
        } else return fail(QStringLiteral("未知镜头操作。"));
        finish(*ep);
    } else if (operation == QStringLiteral("split_episode")) {
        auto boundary = std::find_if(ep->scenes.cbegin(), ep->scenes.cend(),
            [&](const auto& scene) { return scene.id == boundaryId; });
        if (boundary == ep->scenes.cend() || boundary == ep->scenes.cbegin())
            return fail(QStringLiteral("请从第二个或之后的场次开始拆分，前后各保留至少一场。"));
        EpisodeDraft second;
        second.id = identity();
        second.title = ep->title + QStringLiteral("（后半集）");
        second.brief = ep->brief;
        second.brief.targetDuration = QStringLiteral("");
        second.bibleItemIds = ep->bibleItemIds;
        QSet<QString> movedScenes;
        const auto position = std::distance(ep->scenes.cbegin(), boundary);
        second.scenes = ep->scenes.mid(position);
        ep->scenes = ep->scenes.mid(0, position);
        for (auto& scene : second.scenes) {
            movedScenes.insert(scene.id);
            scene.contentStatus = QStringLiteral("draft");
        }
        const auto transfer = [&](auto& source, auto& destination) {
            for (const auto& item : source) if (movedScenes.contains(item.sceneId)) destination.append(item);
            source.erase(std::remove_if(source.begin(), source.end(),
                [&](const auto& item) { return movedScenes.contains(item.sceneId); }), source.end());
        };
        transfer(ep->scriptBlocks, second.scriptBlocks);
        transfer(ep->shots, second.shots);
        transfer(ep->visualReferences, second.visualReferences);
        if (!linksWithin(*ep) || !linksWithin(second))
            return fail(QStringLiteral("拆分位置两侧存在跨集的镜头—段落或参考—镜头关联。请先调整这些关联，再拆分；正式内容未变化。"));
        // 历史版本保留在原集且不删减文字；已移动的场次关联解除，避免假指向。
        for (auto& version : ep->scriptVersions)
            for (auto& block : version.blocks)
                if (movedScenes.contains(block.sceneId)) block.sceneId.clear();
        ep->brief.targetDuration = QStringLiteral("");
        finish(*ep);
        finish(second);
        copyEpisodeVoiceProfiles(draft, ep->id, second.id);
        QSet<QString> movedBlocks, movedLines;
        for (const auto& block : second.scriptBlocks) movedBlocks.insert(block.id);
        for (const auto& line : draft->dialogueLines)
            if (line.episodeId == ep->id && line.originalLineId.isEmpty()
                && line.sourceVersionId.isEmpty() && movedBlocks.contains(line.sourceBlockId)) movedLines.insert(line.id);
        for (auto& line : draft->dialogueLines)
            if (movedLines.contains(line.id) || movedLines.contains(line.originalLineId)) {
                line.episodeId = second.id;
                for (auto& audio : line.audioCandidates) if (audio.shotId.isEmpty()) audio.positionUnresolved = true;
            }
        for (auto& cue : draft->soundCues) if (cue.episodeId == ep->id && movedScenes.contains(cue.sceneId)) cue.episodeId = second.id;
        const auto index = std::distance(draft->episodes.begin(), ep);
        const auto originalEpisodeId = ep->id;
        draft->episodes.insert(index + 1, second);
        relocateSubtitleTracks(draft, originalEpisodeId, second.id, false);
        *summary = QStringLiteral("从所选场次起移入新集，保留场次、段落、镜头和参考的身份。未关联场次的段落留在原集。两集简报暂时沿用，目标时长重新待定。历史版本和导入记录保留在原集；历史版本中已移动场次的关联解除，文字保留。请复核两集设定与时长。");
    } else if (operation == QStringLiteral("merge_episode")) {
        const auto index = std::distance(draft->episodes.begin(), ep);
        if (index + 1 >= draft->episodes.size()) return fail(QStringLiteral("没有可合并的下一集。"));
        const auto second = draft->episodes[index + 1];
        if (!mergeEpisodeVoiceProfiles(draft, second.id, ep->id, error)) return false;
        for (auto& line : draft->dialogueLines) if (line.episodeId == second.id) {
            line.episodeId = ep->id;
            for (auto& audio : line.audioCandidates) if (audio.shotId.isEmpty()) audio.positionUnresolved = true;
        }
        for (auto& cue : draft->soundCues) if (cue.episodeId == second.id) {
            cue.episodeId = ep->id;
            if (cue.sceneId.isEmpty()) cue.positionUnresolved = true;
        }
        relocateSubtitleTracks(draft, second.id, ep->id, true);
        relocateEpisodeEditSequences(draft, second.id, ep->id);
        ep->title = joined(ep->title, second.title).replace(QLatin1Char('\n'), QStringLiteral(" / "));
        mergeBrief(ep->brief, second.brief);
        ep->scenes.append(second.scenes);
        ep->scriptBlocks.append(second.scriptBlocks);
        ep->shots.append(second.shots);
        ep->visualReferences.append(second.visualReferences);
        ep->scriptVersions.append(second.scriptVersions);
        ep->bibleItemIds.append(second.bibleItemIds);
        ep->bibleItemIds.removeDuplicates();
        for (auto& record : draft->documentImports) if (record.episodeId == second.id) record.episodeId = ep->id;
        finish(*ep);
        draft->episodes.removeAt(index + 1);
        *summary = QStringLiteral("将下一集完整追加到本集，保留场次、正文、镜头、参考、语言版本和导入原件。不同简报字段并列保留，需人工整理时长和语言。下一集身份移除，已生成的旧候选不自动迁移，历史记录仍可追溯。");
    } else {
        auto scene = std::find_if(ep->scenes.begin(), ep->scenes.end(),
            [&](const auto& item) { return item.id == targetId; });
        if (scene == ep->scenes.end()) return fail(QStringLiteral("所选场次不存在。"));
        const auto index = std::distance(ep->scenes.begin(), scene);
        if (operation == QStringLiteral("split_scene")) {
            const auto boundary = std::find_if(ep->scriptBlocks.cbegin(), ep->scriptBlocks.cend(),
                [&](const auto& block) { return block.id == boundaryId && block.sceneId == targetId; });
            if (boundary == ep->scriptBlocks.cend()) return fail(QStringLiteral("请选择属于该场次的段落。"));
            if (std::none_of(ep->scriptBlocks.cbegin(), boundary,
                    [&](const auto& block) { return block.sceneId == targetId; }))
                return fail(QStringLiteral("拆分前后各需至少一个段落。"));
            SceneDraft second = *scene;
            second.id = identity();
            second.title += QStringLiteral("（后半场）");
            second.contentStatus = scene->contentStatus = QStringLiteral("draft");
            second.targetDurationSeconds = scene->targetDurationSeconds = 0;
            QSet<QString> movedBlocks, movedShots;
            const auto position = std::distance(ep->scriptBlocks.cbegin(), boundary);
            for (qsizetype i = position; i < ep->scriptBlocks.size(); ++i) {
                auto& block = ep->scriptBlocks[i];
                if (block.sceneId != targetId) continue;
                movedBlocks.insert(block.id);
                block.sceneId = second.id;
                block.contentStatus = QStringLiteral("draft");
            }
            for (auto& shot : ep->shots) {
                if (shot.sceneId != targetId || shot.scriptBlockIds.isEmpty()) continue;
                if (std::all_of(shot.scriptBlockIds.cbegin(), shot.scriptBlockIds.cend(),
                        [&](const auto& id) { return movedBlocks.contains(id); })) {
                    shot.sceneId = second.id;
                    shot.contentStatus = QStringLiteral("draft");
                    movedShots.insert(shot.id);
                }
            }
            for (auto& reference : ep->visualReferences) {
                if (reference.sceneId == targetId && !reference.shotIds.isEmpty()
                    && std::all_of(reference.shotIds.cbegin(), reference.shotIds.cend(),
                        [&](const auto& id) { return movedShots.contains(id); })) reference.sceneId = second.id;
            }
            for (auto& cue : draft->soundCues) if (cue.episodeId == episodeId && cue.sceneId == targetId) {
                if (movedShots.contains(cue.shotId)) cue.sceneId = second.id;
                else if (cue.shotId.isEmpty()) cue.positionUnresolved = true;
            }
            ep->scenes.insert(index + 1, second);
            *summary = QStringLiteral("所选段落及其后属于本场的段落移入新场。只引用这些段落的镜头及只引用已移动镜头的参考随之移动；无关联或跨两部分的镜头/参考留在原场待复核。原有场次说明暂时沿用，两场时长重新待定。历史版本不改写。");
        } else if (operation == QStringLiteral("merge_scene")) {
            if (index + 1 >= ep->scenes.size()) return fail(QStringLiteral("没有可合并的下一场。"));
            const auto second = ep->scenes[index + 1];
            scene->title = joined(scene->title, second.title).replace(QLatin1Char('\n'), QStringLiteral(" / "));
            scene->goal = joined(scene->goal, second.goal);
            scene->conflictOrTurn = joined(scene->conflictOrTurn, second.conflictOrTurn);
            if (scene->targetDurationSeconds > 0 && second.targetDurationSeconds > 0) {
                if (scene->targetDurationSeconds + second.targetDurationSeconds > 86400)
                    return fail(QStringLiteral("合并后的目标时长超过一天，请先调整场次时长。"));
                scene->targetDurationSeconds += second.targetDurationSeconds;
            } else scene->targetDurationSeconds = 0;
            for (auto field : {&SceneBreakdown::location, &SceneBreakdown::timeOfDay,
                     &SceneBreakdown::characters, &SceneBreakdown::props,
                     &SceneBreakdown::actionSummary, &SceneBreakdown::emotionalGoal,
                     &SceneBreakdown::visualToneException})
                scene->breakdown.*field = joined(scene->breakdown.*field, second.breakdown.*field);
            QString breakdownError;
            if (!validateSceneBreakdown(scene->breakdown, &breakdownError)) return fail(breakdownError);
            if (scene->breakdown.setting != second.breakdown.setting) scene->breakdown.setting = QStringLiteral("mixed");
            scene->bibleItemIds.append(second.bibleItemIds);
            scene->bibleItemIds.removeDuplicates();
            scene->contentStatus = QStringLiteral("draft");
            const auto remap = [&](auto& items) {
                for (auto& item : items) if (item.sceneId == second.id) item.sceneId = targetId;
            };
            remap(ep->scriptBlocks); remap(ep->shots); remap(ep->visualReferences);
            for (auto& version : ep->scriptVersions) remap(version.blocks);
            for (auto& cue : draft->soundCues) if (cue.episodeId == episodeId && cue.sceneId == second.id) {
                cue.sceneId = targetId;
                if (cue.shotId.isEmpty()) cue.positionUnresolved = true;
            }
            ep->scenes.removeAt(index + 1);
            *summary = QStringLiteral("下一场合入当前场。不同场次信息并列保留，全部正文、镜头、参考及版本中的场次关联改指当前场，正文顺序不变。两场时长均明确时相加，否则待决定。合并结果需重新确认。");
        } else return fail(QStringLiteral("不支持的结构操作。"));
        finish(*ep);
    }
    renumber(draft->episodes);
    draft->contentStatus = QStringLiteral("draft");
    return true;
}
} // 命名空间 sceneforge::project
