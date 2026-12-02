#include "projectcontroller.h"

#include <QJsonObject>
#include <algorithm>
#include <utility>

namespace sceneforge::project {

bool ProjectController::setShotScene(const QString& shotId, const QString& sceneId)
{
    auto* episode = selectedEpisode();
    if (!episode) {
        setError(QStringLiteral("请先选择剧集。"));
        return false;
    }
    const auto shot = std::find_if(episode->shots.begin(), episode->shots.end(),
        [&](const ShotDraft& item) { return item.id == shotId; });
    if (shot == episode->shots.end()
        || std::none_of(episode->scenes.cbegin(), episode->scenes.cend(),
            [&](const SceneDraft& item) { return item.id == sceneId; })) {
        setError(QStringLiteral("镜头或所属场次不存在于当前剧集。"));
        return false;
    }
    clearError();
    if (shot->sceneId == sceneId) return true;
    // 调整所属场次时保留镜头身份及已有段落、设定和参考关联。
    shot->sceneId = sceneId;
    shot->contentStatus = QStringLiteral("draft");
    invalidateConfirmation(episode);
    markDraftChanged();
    return true;
}

bool ProjectController::updateShotDesign(const QString& projectId, const QString& episodeId,
                                        const QVariantMap& baseline, const QString& description,
                                        const QVariantMap& design)
{
    auto* episode = selectedEpisode();
    if (!episode || projectId != currentProjectId() || episodeId != episode->id) {
        setError(QStringLiteral("作品或剧集已切换，请重新打开镜头设计。"));
        return false;
    }
    const auto shotId = baseline.value(QStringLiteral("id")).toString();
    const auto current = shots();
    const auto snapshot = std::find_if(current.begin(), current.end(), [&](const QVariant& value) {
        return value.toMap().value(QStringLiteral("id")) == shotId;
    });
    // QML 往返会把 QStringList 转为 QVariantList，按相同内容比较，避免误判过期。
    if (snapshot == current.end()
        || QJsonObject::fromVariantMap(snapshot->toMap()) != QJsonObject::fromVariantMap(baseline)) {
        setError(QStringLiteral("镜头内容、顺序或关联已变化，请重新打开设计后核对。"));
        return false;
    }
    ShotDesign candidate;
    QString error;
    if (!readShotDesign(QJsonObject::fromVariantMap(design), &candidate, &error)) {
        setError(error);
        return false;
    }
    auto shot = std::find_if(episode->shots.begin(), episode->shots.end(), [&](const ShotDraft& value) {
        return value.id == shotId;
    });
    if (shot == episode->shots.end()) return false;
    clearError();
    if (shot->design == candidate && shot->description == description) return true;
    shot->design = candidate;
    shot->description = description.isNull() ? QStringLiteral("") : description;
    shot->contentStatus = QStringLiteral("draft");
    invalidateConfirmation(episode);
    markDraftChanged();
    return true;
}

bool ProjectController::moveShot(const QString& shotId, int direction)
{
    auto* episode = selectedEpisode();
    if (!episode || (direction != -1 && direction != 1)) {
        setError(QStringLiteral("请先选择剧集，并使用上移或下移调整镜头。"));
        return false;
    }
    const auto shot = std::find_if(episode->shots.begin(), episode->shots.end(), [&](const ShotDraft& value) {
        return value.id == shotId;
    });
    if (shot == episode->shots.end()) {
        setError(QStringLiteral("所选镜头不存在。"));
        return false;
    }
    const auto index = std::distance(episode->shots.begin(), shot);
    const auto target = index + direction;
    if (target < 0 || target >= episode->shots.size()) {
        setError(QStringLiteral("镜头已位于顺序边界。"));
        return false;
    }
    // 只调整显示位置，不重建镜头身份或更换任何引用目标。
    std::swap(episode->shots[index], episode->shots[target]);
    for (qsizetype i = 0; i < episode->shots.size(); ++i) episode->shots[i].sortOrder = static_cast<int>(i);
    invalidateConfirmation(episode);
    clearError();
    markDraftChanged();
    return true;
}

} // 命名空间 sceneforge::project
