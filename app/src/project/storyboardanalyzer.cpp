#include "storyboardanalyzer.h"

#include "continuityanalyzer.h"
#include "durationtarget.h"
#include "qualityfinding.h"
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <cmath>

namespace sceneforge::project {
namespace {
QVariantMap resolveScope(const ProjectDraft& project, const QString& type, const QString& targetId)
{
    if (type == QStringLiteral("project")) {
        if (!targetId.isEmpty()) return {};
        return {{"type", type}, {"targetId", targetId}, {"title", QStringLiteral("全作品分镜")}};
    }
    if (targetId.isEmpty()) return {};
    for (const auto& episode : project.episodes) {
        QString title;
        bool matched = type == QStringLiteral("episode") && episode.id == targetId;
        if (matched) title = episode.title;
        if (type == QStringLiteral("scene")) {
            for (const auto& scene : episode.scenes) {
                if (scene.id != targetId) continue;
                matched = true;
                title = episode.title + QStringLiteral(" · 场次 %1：%2").arg(scene.sortOrder + 1).arg(scene.title);
            }
        }
        if (type == QStringLiteral("shot")) {
            for (const auto& shot : episode.shots) {
                if (shot.id != targetId) continue;
                matched = true;
                title = episode.title + QStringLiteral(" · 镜头 %1：%2").arg(shot.sortOrder + 1).arg(shot.title);
            }
        }
        if (matched) return {{"type", type}, {"targetId", targetId},
                             {"episodeId", episode.id}, {"title", title}};
    }
    return {};
}

QString fingerprint(const QJsonObject& value)
{
    return QString::fromUtf8(QJsonDocument(value).toJson(QJsonDocument::Compact));
}
QString secondsText(double value)
{
    return QStringLiteral("%1 秒").arg(QString::number(value, 'g', 12));
}
QVariantMap durationSummary(const QList<const ShotDraft*>& shots, const QString& targetText,
                            int emptySceneCount = 0)
{
    double seconds = 0;
    int known = 0;
    for (const auto* shot : shots) {
        if (std::isfinite(shot->design.durationSeconds) && shot->design.durationSeconds > 0) {
            seconds += shot->design.durationSeconds;
            ++known;
        }
    }
    const bool finite = std::isfinite(seconds);
    const bool complete = !shots.isEmpty() && known == shots.size() && emptySceneCount == 0 && finite;
    const auto target = parseDurationTarget(targetText);
    QString state;
    QString comparison;
    // 不完整的计划只能据已知部分判断超出，不能宣称偏短或符合目标。
    if (!finite) {
        state = QStringLiteral("overflow");
        comparison = QStringLiteral("合计数值过大，请检查镜头时长。");
    } else if (shots.isEmpty()) {
        state = QStringLiteral("no_shots");
        comparison = QStringLiteral("尚无镜头，暂不比较目标。");
    } else if (!target) {
        state = targetText.trimmed().isEmpty() ? QStringLiteral("target_missing") : QStringLiteral("target_invalid");
        comparison = targetText.trimmed().isEmpty() ? QStringLiteral("目标时长待决定。") : QStringLiteral("目标时长无法识别，暂不比较。");
    } else if (seconds - target->maximumSeconds > 1e-9 * std::max(1.0, target->maximumSeconds)) {
        state = QStringLiteral("over");
        comparison = QStringLiteral("%1超出目标上限 %2。")
            .arg(complete ? QString() : QStringLiteral("仅已填部分已"), secondsText(seconds - target->maximumSeconds));
    } else if (!complete) {
        state = QStringLiteral("incomplete");
        comparison = QStringLiteral("计划尚不完整，暂不判断偏短或符合目标。");
    } else if (target->minimumSeconds - seconds > 1e-9 * std::max(1.0, target->minimumSeconds)) {
        state = QStringLiteral("under");
        comparison = QStringLiteral("比目标下限少 %1。").arg(secondsText(target->minimumSeconds - seconds));
    } else {
        state = QStringLiteral("within");
        comparison = QStringLiteral("已填镜头合计在目标范围内。");
    }
    QString display = shots.isEmpty() ? QStringLiteral("尚无镜头")
        : QStringLiteral("已填 %1 / %2 镜头，合计 %3；%4 个时长待决定")
            .arg(known).arg(shots.size()).arg(finite ? secondsText(seconds) : QStringLiteral("无法计算"))
            .arg(shots.size() - known);
    if (emptySceneCount > 0) display += QStringLiteral("；%1 场尚无镜头").arg(emptySceneCount);
    return {{"shotCount", shots.size()}, {"knownShotCount", known}, {"missingShotCount", shots.size() - known},
            {"knownSeconds", finite ? QVariant(seconds) : QVariant()}, {"complete", complete},
            {"emptySceneCount", emptySceneCount}, {"state", state}, {"display", display},
            {"targetText", targetText}, {"comparison", comparison}};
}
void appendDurationFinding(QVariantList& findings, const QVariantMap& summary,
                           const QList<const ShotDraft*>& shots, const QString& scopeId,
                           const QString& location, const QVariantMap& reviewedStatuses)
{
    const auto state = summary.value("state").toString();
    if (state != QStringLiteral("over") && state != QStringLiteral("under")
        && state != QStringLiteral("overflow")) return;
    // 排序变化不改变时长依据；镜头身份、时长或覆盖范围变化会产生新的复核记录。
    auto sorted = shots;
    std::sort(sorted.begin(), sorted.end(), [](const auto* a, const auto* b) { return a->id < b->id; });
    QJsonArray durations;
    for (const auto* shot : sorted) durations.append(QJsonObject{{"id", shot->id}, {"sceneId", shot->sceneId},
                                                               {"seconds", shot->design.durationSeconds}});
    findings.append(qualityFinding(QStringLiteral("storyboard_duration_") + state, scopeId, location,
        QStringLiteral("镜头计划时长需复核"), summary.value("display").toString() + QStringLiteral("。目标：")
            + summary.value("targetText").toString() + QStringLiteral("。") + summary.value("comparison").toString(),
        QStringLiteral("核对镜头节奏和目标；本检查不会自动删减或缩短镜头。"),
        fingerprint({{"shots", durations}, {"target", summary.value("targetText").toString()},
                     {"emptyScenes", summary.value("emptySceneCount").toInt()}}), reviewedStatuses));
}
} // 匿名命名空间

QVariantMap StoryboardAnalyzer::analyze(const ProjectDraft& project, const QVariantMap& reviewedStatuses,
                                       const QString& scopeType, const QString& targetId)
{
    const auto scope = resolveScope(project, scopeType, targetId);
    if (scope.isEmpty()) return {{"valid", false}, {"error", QStringLiteral("检查范围或目标已失效，请重新选择。")}};
    const bool checkWholeEpisode = scopeType == QStringLiteral("project") || scopeType == QStringLiteral("episode");
    QVariantList episodes;
    QVariantList findings;
    QHash<QString, const MediaAssetDraft*> mediaAssetsById;
    for (const auto& asset : project.mediaAssets) mediaAssetsById.insert(asset.id, &asset);
    for (const auto& episode : project.episodes) {
        if (scopeType != QStringLiteral("project") && scope.value("episodeId") != episode.id) continue;
        QHash<QString, const SceneDraft*> scenesById;
        QHash<QString, const ScriptBlockDraft*> blocksById;
        QHash<QString, QList<const ShotDraft*>> shotsByScene;
        QList<const ShotDraft*> allShots;
        QVariantList shotValues;
        for (const auto& scene : episode.scenes) scenesById.insert(scene.id, &scene);
        for (const auto& block : episode.scriptBlocks) blocksById.insert(block.id, &block);
        int unlinked = 0;
        for (const auto& shot : episode.shots) {
            if (scopeType == QStringLiteral("scene") && shot.sceneId != targetId) continue;
            if (scopeType == QStringLiteral("shot") && shot.id != targetId) continue;
            allShots.append(&shot);
            const auto* scene = scenesById.value(shot.sceneId, nullptr);
            if (scene) shotsByScene[scene->id].append(&shot);
            else ++unlinked;
            const auto location = episode.title + QStringLiteral(" · ")
                + (scene ? QStringLiteral("场次 %1：%2").arg(scene->sortOrder + 1).arg(scene->title)
                         : QStringLiteral("未关联有效场次"))
                + QStringLiteral(" · 镜头 %1：%2").arg(shot.sortOrder + 1).arg(shot.title);
            if (scopeType == QStringLiteral("shot")) {
                shotValues.append(QVariantMap{{"id", shot.id}, {"title", location},
                    {"display", std::isfinite(shot.design.durationSeconds) && shot.design.durationSeconds > 0
                        ? QStringLiteral("预计 %1").arg(secondsText(shot.design.durationSeconds)) : QStringLiteral("时长待决定")}});
            }
            // 限定输出范围，但读取本集完整关联依据，保证局部与全作品提示身份一致。
            QJsonArray spokenBlocks;
            for (const auto& id : shot.scriptBlockIds) {
                const auto* block = blocksById.value(id, nullptr);
                if (block && !block->text.trimmed().isEmpty()
                    && (block->blockType == QStringLiteral("dialogue") || block->blockType == QStringLiteral("narration")
                        || block->blockType == QStringLiteral("voice_over"))) {
                    spokenBlocks.append(QJsonObject{{"id", id}, {"type", block->blockType}, {"text", block->text}});
                }
            }
            // 只有有效关联到已登记音频素材的对应用途，才视为已经具备对白/旁白声音资料。
            QJsonArray spokenAudioLinks;
            for (const auto& link : shot.mediaAssets) {
                if (link.usage != QStringLiteral("dialogue") && link.usage != QStringLiteral("narration")) continue;
                const auto* asset = mediaAssetsById.value(link.assetId, nullptr);
                spokenAudioLinks.append(QJsonObject{{"assetId", link.assetId}, {"usage", link.usage},
                    {"mediaType", asset ? asset->mediaType : QString()}});
            }
            bool spokenAudioCovered = !spokenBlocks.isEmpty();
            for (const auto& spokenValue : spokenBlocks) {
                const auto spoken = spokenValue.toObject();
                const auto requiredUsage = spoken.value(QStringLiteral("type")).toString() == QStringLiteral("dialogue")
                    ? QStringLiteral("dialogue") : QStringLiteral("narration");
                const bool hasMatchingAudio = std::any_of(shot.mediaAssets.cbegin(), shot.mediaAssets.cend(),
                    [&](const ShotMediaLinkDraft& link) {
                        const auto* asset = mediaAssetsById.value(link.assetId, nullptr);
                        return link.usage == requiredUsage && asset != nullptr
                            && asset->mediaType == QStringLiteral("audio");
                    });
                spokenAudioCovered = spokenAudioCovered && hasMatchingAudio;
            }
            const auto evidence = fingerprint({{"sceneId", shot.sceneId}, {"description", shot.description},
                {"design", shotDesignToJson(shot.design)}, {"spokenBlocks", spokenBlocks},
                {"spokenAudioLinks", spokenAudioLinks}});
            const auto add = [&](const QString& code, const QString& title, const QString& reason, const QString& suggestion) {
                auto item = qualityFinding(code, shot.id, location, title, reason, suggestion, evidence, reviewedStatuses);
                item.insert(QStringLiteral("episodeId"), episode.id);
                item.insert(QStringLiteral("shotId"), shot.id);
                findings.append(item);
            };
            if (!scene) add(QStringLiteral("shot_scene_missing"), QStringLiteral("镜头场次关联待补充"),
                QStringLiteral("该镜头没有关联到本集有效场次，时长仍计入本集汇总。"),
                QStringLiteral("在镜头卡片选择所属场次，或保留为待决定。"));
            if (shot.design.subject.trimmed().isEmpty()) add(QStringLiteral("shot_subject_missing"),
                QStringLiteral("画面主体待核对"), QStringLiteral("专业字段“画面主体”为空；此规则不推断自然语言描述。"),
                QStringLiteral("补充主要人物、物体或环境；描述已经充分时可以忽略。"));
            if (shot.design.action.trimmed().isEmpty()) add(QStringLiteral("shot_action_missing"),
                QStringLiteral("画面动作待核对"), QStringLiteral("专业字段“画面动作”为空；静止画面也可以是有意设计。"),
                QStringLiteral("补充可见动作、变化或静止意图；也可以保留待决定。"));
            if (!spokenBlocks.isEmpty() && !spokenAudioCovered && shot.design.soundNotes.trimmed().isEmpty()) add(QStringLiteral("shot_sound_missing"),
                QStringLiteral("声音提示待补充"), QStringLiteral("该镜头关联了 %1 段非空对白、旁白或画外音，但声音提示为空。")
                    .arg(spokenBlocks.size()), QStringLiteral("核对说话人物、声音来源或静音安排；不自动推断音效和配乐。"));
            if (!std::isfinite(shot.design.durationSeconds) || shot.design.durationSeconds <= 0) add(
                QStringLiteral("shot_duration_missing"), QStringLiteral("镜头时长待决定"),
                QStringLiteral("预计时长未填写有效正数，没有作为零时长参与完成度判断。"),
                QStringLiteral("在镜头设计中填写预计秒数；暂不确定时可继续保留空白。"));
        }
        QVariantList sceneValues;
        int emptySceneCount = 0;
        for (const auto& scene : episode.scenes) {
            if (scopeType == QStringLiteral("shot")) continue;
            if (scopeType == QStringLiteral("scene") && scene.id != targetId) continue;
            const auto shots = shotsByScene.value(scene.id);
            const auto title = QStringLiteral("场次 %1：%2").arg(scene.sortOrder + 1).arg(scene.title);
            const auto location = episode.title + QStringLiteral(" · ") + title;
            auto summary = durationSummary(shots, scene.targetDurationSeconds > 0
                ? QString::number(scene.targetDurationSeconds) + QStringLiteral(" 秒") : QString());
            summary.insert(QStringLiteral("id"), scene.id);
            summary.insert(QStringLiteral("title"), title);
            sceneValues.append(summary);
            appendDurationFinding(findings, summary, shots, scene.id, location, reviewedStatuses);
            if (shots.isEmpty()) {
                ++emptySceneCount;
                findings.append(qualityFinding(QStringLiteral("scene_shots_missing"), scene.id, location,
                    QStringLiteral("场次尚无镜头"), QStringLiteral("此场尚未建立镜头，不能用零秒判断时长不足。"),
                    QStringLiteral("可以先继续写剧本，准备好后再建立镜头。"),
                    fingerprint({{"title", scene.title}, {"target", scene.targetDurationSeconds}}), reviewedStatuses));
            }
        }
        const QVariantList continuityFindings = ContinuityAnalyzer::analyzeEpisode(
            project, episode, reviewedStatuses, scopeType, targetId);
        for (const QVariant& finding : continuityFindings) findings.append(finding);
        // 局部镜头集合不能冒充整集计划；只在检查整集或全作品时比较集目标。
        QVariantMap summary;
        if (checkWholeEpisode) {
            summary = durationSummary(allShots, episode.brief.targetDuration, emptySceneCount);
            appendDurationFinding(findings, summary, allShots, episode.id, episode.title, reviewedStatuses);
        }
        summary.insert(QStringLiteral("summaryAvailable"), checkWholeEpisode);
        summary.insert(QStringLiteral("id"), episode.id);
        summary.insert(QStringLiteral("title"), episode.title);
        summary.insert(QStringLiteral("unlinkedShotCount"), unlinked);
        summary.insert(QStringLiteral("scenes"), sceneValues);
        summary.insert(QStringLiteral("shots"), shotValues);
        episodes.append(summary);
    }
    for (auto& value : findings) {
        auto item = value.toMap();
        item.insert(QStringLiteral("category"), QStringLiteral("storyboard"));
        value = item;
    }
    return {{"valid", true}, {"scope", scope}, {"episodes", episodes}, {"findings", findings}, {"basis", QStringLiteral(
        "按已填写的镜头预计时长逐镜相加，未填时长与尚无镜头的场次单独列出。"
        "这不是文本估算或实际成片时长，未计入重叠、转场和剪辑。连续性提示只匹配结构化名称、明确关联和有限的相反词线索；无法判断别名、复杂时序、隐含关系或图片实际画面，所有提示都需人工复核。")}};
}
} // 命名空间 sceneforge::project
