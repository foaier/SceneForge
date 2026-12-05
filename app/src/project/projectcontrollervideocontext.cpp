#include "projectcontroller.h"

#include "shotmediaasset.h"
#include "visualasset.h"
#include "../ai/aivideotaskrecordcodec.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

#include <algorithm>

namespace sceneforge::project {
namespace {

// 媒体路径由作品记录解析，拒绝越界、链接和内容变化，不能信任文件名或扩展名。
QString checkedVideoFile(const QString& root, const MediaAssetDraft& asset)
{
    const QString path = shotMediaAssetFile(root, asset);
    const QString base = QFileInfo(root).canonicalFilePath();
    const QFileInfo file(path);
    const QString canonical = file.canonicalFilePath();
    if (path.isEmpty() || base.isEmpty() || canonical.isEmpty() || file.isSymLink()
        || !canonical.startsWith(base + QLatin1Char('/'), Qt::CaseInsensitive)
        || file.size() > 512LL * 1024LL * 1024LL) return {};
    QFile input(canonical);
    if (!input.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&input)
        || QString::fromLatin1(hash.result().toHex()) != asset.sha256) return {};
    return canonical;
}

} // 命名空间

QVariantList ProjectController::videoGenerationReferenceOptions() const
{
    QVariantList result;
    QSet<QString> seen;
    for (const EpisodeDraft& episode : m_draft.episodes) {
        for (const VisualReferenceDraft& reference : episode.visualReferences) {
            for (const QVariant& value : reference.assets) {
                const QVariantMap asset = value.toMap();
                const QString id = asset.value(QStringLiteral("id")).toString();
                if (seen.contains(id)) continue;
                seen.insert(id);
                result.append(QVariantMap{
                    {QStringLiteral("id"), id}, {QStringLiteral("mediaType"), QStringLiteral("image")},
                    {QStringLiteral("title"), reference.title + QStringLiteral(" · ")
                        + asset.value(QStringLiteral("source")).toString()},
                    {QStringLiteral("format"), asset.value(QStringLiteral("format"))},
                    {QStringLiteral("sha256"), asset.value(QStringLiteral("sha256"))},
                    {QStringLiteral("rightsStatus"), asset.value(QStringLiteral("rightsStatus"))},
                    {QStringLiteral("referenceId"), reference.id}});
            }
        }
    }
    for (const MediaAssetDraft& asset : m_draft.mediaAssets) {
        if (asset.mediaType != QStringLiteral("video")
            || asset.sourceType != QStringLiteral("imported")
            || asset.rightsStatus == QStringLiteral("unusable")) continue;
        result.append(QVariantMap{
            {QStringLiteral("id"), asset.id}, {QStringLiteral("mediaType"), asset.mediaType},
            {QStringLiteral("title"), asset.sourceName}, {QStringLiteral("format"), asset.format},
            {QStringLiteral("sha256"), asset.sha256},
            {QStringLiteral("rightsStatus"), asset.rightsStatus}});
    }
    // 只允许已由用户接受或留作备选的视频进入后续镜头参考清单。
    for (const AiGenerationTaskDraft& task : m_draft.aiGenerationTasks) {
        if (task.operation != QStringLiteral("video_generate")
            || task.targetType != QStringLiteral("shot")) continue;
        const QJsonDocument document = QJsonDocument::fromJson(task.candidateText.toUtf8());
        QList<ai::AiVideoCandidateRecord> candidates;
        if (!document.isArray()
            || !ai::AiVideoTaskRecordCodec::decodeCandidates(document.array(), &candidates)) continue;
        for (const ai::AiVideoCandidateRecord& candidate : candidates) {
            if ((candidate.reviewStatus != QStringLiteral("accepted")
                 && candidate.reviewStatus != QStringLiteral("alternate"))
                || seen.contains(candidate.mediaAssetId)) continue;
            const auto asset = std::find_if(m_draft.mediaAssets.cbegin(),
                m_draft.mediaAssets.cend(), [&candidate](const MediaAssetDraft& value) {
                    return value.id == candidate.mediaAssetId
                        && value.mediaType == QStringLiteral("video")
                        && value.sourceType == QStringLiteral("generated");
                });
            if (asset == m_draft.mediaAssets.cend()) continue;
            seen.insert(candidate.mediaAssetId);
            const QJsonObject partialReference = candidate.metadata
                .value(QStringLiteral("partialReference")).toObject();
            QStringList partialAspects;
            for (const QJsonValue& aspect : partialReference
                     .value(QStringLiteral("aspectKeys")).toArray()) {
                if (aspect.isString()) partialAspects.append(aspect.toString());
            }
            result.append(QVariantMap{
                {QStringLiteral("id"), asset->id},
                {QStringLiteral("mediaType"), asset->mediaType},
                {QStringLiteral("title"), task.targetTitle + QStringLiteral(" · 已审核视频")},
                {QStringLiteral("format"), asset->format},
                {QStringLiteral("sha256"), asset->sha256},
                {QStringLiteral("rightsStatus"), candidate.rightsStatus},
                {QStringLiteral("reviewStatus"), candidate.reviewStatus},
                {QStringLiteral("referenceRole"), partialAspects.isEmpty()
                    ? QStringLiteral("visual_reference")
                    : QStringLiteral("partial_visual_reference:%1")
                          .arg(partialAspects.join(QLatin1Char(',')))},
                {QStringLiteral("partialReferenceAspects"), partialAspects},
                {QStringLiteral("partialReferenceGuidance"), partialReference
                    .value(QStringLiteral("guidance")).toString()}});
        }
    }
    return result;
}

QVariantMap ProjectController::videoGenerationSnapshot(const QString& shotId,
                                                       const QVariantMap& options) const
{
    const QVariantMap target = aiStoryboardTargetSnapshot(QStringLiteral("shot"), shotId);
    if (!target.value(QStringLiteral("valid")).toBool()) return target;
    const QJsonObject full = QJsonDocument::fromJson(
        target.value(QStringLiteral("targetSnapshotJson")).toString().toUtf8()).object();
    const QStringList excluded = options.value(QStringLiteral("excludedSourceIds")).toStringList();
    QVariantList available;
    QVariantList selected;
    const auto add = [&](const QString& type, const QString& id, const QString& title,
                         const QJsonObject& content, bool enabled) {
        const QVariantMap source{{QStringLiteral("type"), type}, {QStringLiteral("id"), id},
            {QStringLiteral("title"), title}, {QStringLiteral("content"), content.toVariantMap()}};
        available.append(source);
        if (enabled && !excluded.contains(id)) selected.append(source);
    };
    const QList<QPair<QString, QString>> groups{
        {QStringLiteral("shots"), QStringLiteral("includeShot")},
        {QStringLiteral("scenes"), QStringLiteral("includeScene")},
        {QStringLiteral("scriptBlocks"), QStringLiteral("includeScript")},
        {QStringLiteral("bibleItems"), QStringLiteral("includeBible")}};
    for (const auto& group : groups) {
        for (const QJsonValue& value : full.value(group.first).toArray()) {
            const QJsonObject item = value.toObject();
            QString title = item.value(QStringLiteral("title")).toString();
            if (title.isEmpty()) title = item.value(QStringLiteral("name")).toString();
            if (title.isEmpty()) title = item.value(QStringLiteral("blockType")).toString();
            add(group.first, item.value(QStringLiteral("id")).toString(), title, item,
                options.value(group.second, true).toBool());
        }
    }
    add(QStringLiteral("projectBrief"), currentProjectId(), QStringLiteral("作品创作简报"),
        full.value(QStringLiteral("projectBrief")).toObject(),
        options.value(QStringLiteral("includeBrief"), false).toBool());
    add(QStringLiteral("episodeBrief"), full.value(QStringLiteral("episodeId")).toString(),
        QStringLiteral("剧集创作简报"), full.value(QStringLiteral("episodeBrief")).toObject(),
        options.value(QStringLiteral("includeBrief"), false).toBool());
    const QStringList referenceIds = options.value(QStringLiteral("referenceAssetIds")).toStringList();
    if (referenceIds.size() > 8 || QSet<QString>(referenceIds.cbegin(), referenceIds.cend()).size()
                                      != referenceIds.size()) {
        return {{QStringLiteral("valid"), false},
                {QStringLiteral("error"), QStringLiteral("参考素材最多 8 项，且不能重复。")}};
    }
    QVariantList references;
    const QVariantList choices = videoGenerationReferenceOptions();
    for (const QString& id : referenceIds) {
        bool found = false;
        for (const QVariant& value : choices) {
            if (value.toMap().value(QStringLiteral("id")).toString() != id) continue;
            references.append(value);
            found = true;
            break;
        }
        if (!found) return {{QStringLiteral("valid"), false},
            {QStringLiteral("error"), QStringLiteral("已选参考素材不存在，请重新选择。")}};
    }
    const QVariantMap baseline{
        {QStringLiteral("projectId"), currentProjectId()},
        {QStringLiteral("episodeId"), target.value(QStringLiteral("episodeId"))},
        {QStringLiteral("sceneId"), target.value(QStringLiteral("sceneId"))},
        {QStringLiteral("shotId"), shotId},
        {QStringLiteral("selectedContext"), selected},
        {QStringLiteral("references"), references}};
    return {{QStringLiteral("valid"), true},
        {QStringLiteral("targetTitle"), target.value(QStringLiteral("targetTitle"))},
        {QStringLiteral("baseline"), baseline}, {QStringLiteral("availableSources"), available}};
}

QList<ai::AiVideoReference> ProjectController::videoGenerationReferences(
    const QStringList& assetIds, QString* error) const
{
    QString ignored;
    if (!error) error = &ignored;
    error->clear();
    QList<ai::AiVideoReference> result;
    QSet<QString> seen;
    qint64 totalBytes = 0;
    for (const QString& id : assetIds) {
        QString path;
        ai::AiVideoReference input;
        input.assetId = id;
        input.role = QStringLiteral("visual_reference");
        bool forbidden = false;
        for (const EpisodeDraft& episode : m_draft.episodes) {
            for (const VisualReferenceDraft& reference : episode.visualReferences) {
                for (const QVariant& value : reference.assets) {
                    const QVariantMap asset = value.toMap();
                    if (asset.value(QStringLiteral("id")).toString() != id) continue;
                    path = visualAssetFile(currentProjectPath(), asset);
                    input.mediaType = QStringLiteral("image");
                    input.format = asset.value(QStringLiteral("format")).toString();
                    forbidden = asset.value(QStringLiteral("rightsStatus")).toString()
                        == QStringLiteral("unusable");
                }
            }
        }
        for (const MediaAssetDraft& asset : m_draft.mediaAssets) {
            if (asset.id != id || asset.mediaType != QStringLiteral("video")) continue;
            path = checkedVideoFile(currentProjectPath(), asset);
            input.mediaType = QStringLiteral("video");
            input.format = asset.format;
            forbidden = asset.rightsStatus == QStringLiteral("unusable");
        }
        for (const QVariant& optionValue : videoGenerationReferenceOptions()) {
            const QVariantMap option = optionValue.toMap();
            if (option.value(QStringLiteral("id")).toString() == id) {
                input.role = option.value(QStringLiteral("referenceRole"), input.role).toString();
                break;
            }
        }
        QFile file(path);
        if (assetIds.size() > 8 || seen.contains(id) || forbidden || path.isEmpty()
            || !file.open(QIODevice::ReadOnly)
            || (totalBytes += file.size()) > 512LL * 1024LL * 1024LL) {
            *error = QStringLiteral("参考文件缺失、校验失败、禁止使用或体积超过 512 MiB，请替换参考。");
            return {};
        }
        input.content = file.readAll();
        if (file.error() != QFileDevice::NoError || input.content.size() != file.size()) {
            *error = QStringLiteral("参考文件读取失败，请检查存储后重试。");
            return {};
        }
        seen.insert(id);
        result.append(input);
    }
    return result;
}

} // 命名空间 sceneforge::project
