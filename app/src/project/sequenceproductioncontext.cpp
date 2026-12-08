#include "sequenceproductioncontext.h"
#include "sequencemulticam.h"
#include "editsequencecodec.h"
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonArray>

namespace sceneforge::project {
namespace {
QVariantMap target(const QString& episode, const QString& kind, const QString& id, const QString& title, const QString& episodeTitle)
{
    return {{"key", episode + '/' + kind + '/' + id}, {"episodeId", episode}, {"kind", kind}, {"id", id}, {"name", title},
        {"label", episodeTitle + QStringLiteral(" · ") + (kind == "scene" ? QStringLiteral("场次 · ") : QStringLiteral("镜头 · ")) + title}, {"available", true}};
}
QJsonObject shotContent(const ShotDraft& shot)
{
    QJsonArray assets;
    for (const auto& link : shot.mediaAssets) assets.append(QJsonObject{{"assetId", link.assetId}, {"usage", link.usage}, {"sortOrder", link.sortOrder}});
    return {{"id", shot.id}, {"sceneId", shot.sceneId}, {"sortOrder", shot.sortOrder}, {"title", shot.title}, {"description", shot.description},
        {"design", shotDesignToJson(shot.design)}, {"scriptBlocks", QJsonArray::fromStringList(shot.scriptBlockIds)},
        {"bibleItems", QJsonArray::fromStringList(shot.bibleItemIds)}, {"media", assets}};
}
}
QVariantMap sequenceProductionTarget(const ProjectDraft& draft, const QString& episodeId, const QString& kind, const QString& targetId)
{
    Q_UNUSED(episodeId)
    // 场次拆集、合集后按稳定身份查找新归属；不将同名内容视为原来源。
    for (const auto& episode : draft.episodes) {
        if (kind == "scene") for (const auto& scene : episode.scenes) if (scene.id == targetId)
            return target(episode.id, kind, targetId, scene.title, episode.title);
        if (kind == "shot") for (const auto& shot : episode.shots) if (shot.id == targetId)
            return target(episode.id, kind, targetId, shot.title, episode.title);
    }
    return {};
}
QVariantList sequenceProductionTargets(const ProjectDraft& draft, const EditSequenceDraft& sequence)
{
    QVariantList result;
    for (const auto& episode : draft.episodes) if (episode.id == sequence.episodeId) {
        for (const auto& scene : episode.scenes) result.append(target(episode.id, "scene", scene.id, scene.title, episode.title));
        for (const auto& shot : episode.shots) result.append(target(episode.id, "shot", shot.id, shot.title, episode.title));
    }
    return result;
}
QString sequenceProductionMaterialKey(const SequenceReplacementMaterial& material)
{ return material.kind + '/' + material.referenceId + '/' + material.assetId; }
QVariantList sequenceProductionMaterials(const ProjectDraft& draft)
{
    QVariantList result;
    for (const auto& asset : draft.mediaAssets) result.append(QVariantMap{
        {"key", QStringLiteral("media//") + asset.id}, {"kind", "media"}, {"assetId", asset.id}, {"referenceId", ""},
        {"name", asset.sourceName}, {"sha256", asset.sha256}, {"rights", asset.rightsStatus},
        {"label", asset.sourceName + QStringLiteral(" · ") + (asset.mediaType == "audio" ? QStringLiteral("声音") : QStringLiteral("视频"))}});
    for (const auto& episode : draft.episodes) for (const auto& reference : episode.visualReferences) for (const auto& entry : reference.assets) {
        const auto asset = entry.toMap(); const auto id = asset.value("id").toString();
        const auto title = reference.title + QStringLiteral(" · ") + asset.value("source").toString();
        result.append(QVariantMap{{"key", QStringLiteral("visual/") + reference.id + '/' + id}, {"kind", "visual"},
            {"assetId", id}, {"referenceId", reference.id}, {"name", title.left(1000)}, {"sha256", asset.value("sha256")},
            {"rights", asset.value("rightsStatus")}, {"label", episode.title + QStringLiteral(" · 图片 · ") + title}});
    }
    return result;
}
QString sequenceProductionTimelineDigest(const EditSequenceDraft& sequence)
{
    auto content = sequence; content.annotations.clear(); content.lockedIds.clear(); content.syncGroups.clear(); content.productionRecords.clear();
    clearSequenceMulticam(&content);
    QByteArray bytes;
    if (!encodeEditSequence(content, &bytes, nullptr)) return {};
    auto timeline = QJsonDocument::fromJson(bytes).object();
    for (const auto* field : {"formatVersion", "sequenceId", "versionId", "revisionId", "parentVersionId", "name", "annotations", "lockedIds", "syncGroups", "productionRecords"}) timeline.remove(field);
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(timeline).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
}
QString sequenceProductionBasis(const ProjectDraft& draft, const EditSequenceDraft& sequence,
    const QString& episodeId, const QString& kind, const QString& targetId, const QString& timelineDigest)
{
    const auto selected = sequenceProductionTarget(draft, episodeId, kind, targetId);
    if (selected.isEmpty()) return {};
    const auto timeline = timelineDigest.isEmpty() ? sequenceProductionTimelineDigest(sequence) : timelineDigest;
    if (timeline.isEmpty()) return {};
    QJsonObject source;
    for (const auto& episode : draft.episodes) if (episode.id == selected.value("episodeId")) {
        if (kind == "scene") for (const auto& scene : episode.scenes) if (scene.id == targetId) {
            QJsonArray shots;
            for (const auto& shot : episode.shots) if (shot.sceneId == scene.id) shots.append(shotContent(shot));
            source = {{"id", scene.id}, {"title", scene.title}, {"goal", scene.goal}, {"conflict", scene.conflictOrTurn},
                {"targetDurationSeconds", scene.targetDurationSeconds}, {"breakdown", sceneBreakdownToJson(scene.breakdown)},
                {"bibleItems", QJsonArray::fromStringList(scene.bibleItemIds)}, {"shots", shots}};
        }
        if (kind == "shot") for (const auto& shot : episode.shots) if (shot.id == targetId) source = shotContent(shot);
    }
    // 完成确认针对整版剪辑及选定来源；任一剪辑内容变化均保守提示复核，不推断艺术质量。
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(QJsonObject{{"timeline", timeline}, {"source", source}, {"sourceEpisode", selected.value("episodeId").toString()}})
        .toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
}
} // 命名空间 sceneforge::project
