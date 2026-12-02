#include "projectcontroller.h"
#include "scenebiblereferences.h"

#include <QJsonObject>
#include <algorithm>

namespace sceneforge::project {

QVariantMap ProjectController::sceneDetailsSnapshot(const QString& sceneId) const
{
    const auto* episode = selectedEpisode();
    if (!episode) return {};
    const auto items = scenes();
    const auto scene = std::find_if(items.cbegin(), items.cend(), [&](const QVariant& item) {
        return item.toMap().value(QStringLiteral("id")).toString() == sceneId;
    });
    if (scene == items.cend()) return {};
    QVariantList relatedBlocks;
    for (const auto& block : scriptBlocks()) {
        if (block.toMap().value(QStringLiteral("sceneId")).toString() == sceneId) relatedBlocks.append(block);
    }
    const auto index = std::distance(items.cbegin(), scene);
    const auto neighbor = [&](qsizetype position) -> QVariantMap {
        if (position < 0 || position >= items.size()) return {};
        const auto item = items[position].toMap();
        return {{"id", item.value("id")}, {"title", item.value("title")}, {"sortOrder", item.value("sortOrder")}};
    };
    QVariantList choices;
    for (const auto& value : bibleItems()) {
        auto item = value.toMap();
        if (!isSceneBibleType(item.value(QStringLiteral("itemType")).toString())) continue;
        item.remove(QStringLiteral("referenced"));
        choices.append(item);
    }
    return {{"projectId", currentProjectId()}, {"episodeId", episode->id}, {"episodeTitle", episode->title},
        {"scene", scene->toMap()}, {"scriptBlocks", relatedBlocks},
        {"bibleChoices", choices},
        {"previousScene", neighbor(index - 1)}, {"nextScene", neighbor(index + 1)}};
}

bool ProjectController::updateSceneBreakdown(const QVariantMap& baseline, const QVariantMap& breakdown)
{
    return updateSceneDetails(baseline, breakdown, baseline.value(QStringLiteral("scene")).toMap().value(QStringLiteral("bibleItemIds")).toList());
}

bool ProjectController::updateSceneDetails(const QVariantMap& baseline, const QVariantMap& breakdown, const QVariantList& references)
{
    const auto sceneId = baseline.value(QStringLiteral("scene")).toMap().value(QStringLiteral("id")).toString();
    const auto current = sceneDetailsSnapshot(sceneId);
    // 连同窗口中显示的关联剧本一起复核，防止依据变更后仍用旧窗口确认。
    if (current.isEmpty() || QJsonObject::fromVariantMap(current) != QJsonObject::fromVariantMap(baseline)) {
        setError(QStringLiteral("作品、剧集、场次、关联剧本或可选设定已变化，请重新打开场次信息后核对。"));
        return false;
    }
    SceneBreakdown candidate;
    QString error;
    if (!readSceneBreakdown(QJsonObject::fromVariantMap(breakdown), &candidate, &error)) {
        setError(error);
        return false;
    }
    QStringList ids;
    for (const auto& reference : references) {
        if (reference.metaType().id() != QMetaType::QString) {
            setError(QStringLiteral("场次关联的设定身份格式无效。"));
            return false;
        }
        ids.append(reference.toString());
    }
    if (!validateSceneBibleReferences(ids, m_draft.bibleItems, &error)) {
        setError(error);
        return false;
    }
    std::sort(ids.begin(), ids.end());
    auto* episode = selectedEpisode();
    const auto scene = std::find_if(episode->scenes.begin(), episode->scenes.end(), [&](const SceneDraft& item) {
        return item.id == sceneId;
    });
    clearError();
    if (scene->breakdown == candidate && scene->bibleItemIds == ids) return true;
    scene->breakdown = candidate;
    scene->bibleItemIds = ids;
    scene->contentStatus = QStringLiteral("draft");
    invalidateConfirmation(episode);
    markDraftChanged();
    return true;
}
} // 命名空间 sceneforge::project
