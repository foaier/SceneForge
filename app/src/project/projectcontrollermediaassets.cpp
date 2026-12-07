#include "projectcontroller.h"

#include "shotmediaasset.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <algorithm>

namespace sceneforge::project {

bool ProjectController::importShotMediaAsset(const QString& shotId,
                                             const QString& mediaType,
                                             const QUrl& source,
                                             const QString& usage)
{
    if (!ensureNoPackageTask()) return false;
    EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr || !source.isLocalFile()) {
        setError(QStringLiteral("请先打开作品，并选择本机媒体文件。"));
        return false;
    }
    auto shot = std::find_if(episode->shots.begin(), episode->shots.end(),
        [&shotId](const ShotDraft& item) { return item.id == shotId; });
    if (shot == episode->shots.end() || !isShotMediaUsage(mediaType, usage)) {
        setError(QStringLiteral("镜头不存在，或素材类型与用途不匹配。"));
        return false;
    }

    ProjectDraft previous = m_draft;
    MediaAssetDraft imported;
    QString importError;
    if (!storeShotMediaAsset(currentProjectPath(), source.toLocalFile(), mediaType,
                             &imported, &importError)) {
        setError(importError);
        return false;
    }

    auto existing = std::find_if(m_draft.mediaAssets.begin(), m_draft.mediaAssets.end(),
        [&imported](const MediaAssetDraft& asset) {
            return asset.mediaType == imported.mediaType
                   && asset.format == imported.format
                   && asset.fileSize == imported.fileSize
                   && asset.sha256 == imported.sha256;
        });
    QString assetId = imported.id;
    if (existing != m_draft.mediaAssets.end()) {
        QFile::remove(QDir(currentProjectPath()).filePath(imported.relativePath));
        assetId = existing->id;
    } else {
        m_draft.mediaAssets.append(imported);
    }

    episode = selectedEpisode();
    shot = std::find_if(episode->shots.begin(), episode->shots.end(),
        [&shotId](const ShotDraft& item) { return item.id == shotId; });
    const auto existingLink = std::find_if(shot->mediaAssets.begin(), shot->mediaAssets.end(),
        [&assetId](const ShotMediaLinkDraft& link) { return link.assetId == assetId; });
    if (existingLink == shot->mediaAssets.end()) {
        shot->mediaAssets.append(ShotMediaLinkDraft{
            assetId, usage, static_cast<int>(shot->mediaAssets.size())});
    } else {
        existingLink->usage = usage;
    }
    shot->contentStatus = QStringLiteral("draft");
    invalidateConfirmation(episode);
    markDraftChanged();

    QString saveError;
    if (!persistDraftImmediately(&saveError)) {
        m_draft = previous;
        QFile::remove(QDir(currentProjectPath()).filePath(imported.relativePath));
        emit draftChanged();
        setError(saveError);
        return false;
    }
    clearError();
    return true;
}

bool ProjectController::setShotMediaAsset(const QString& shotId,
                                          const QString& assetId,
                                          const QString& usage,
                                          bool linked)
{
    if (!ensureNoPackageTask()) return false;
    EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        setError(QStringLiteral("请先打开作品并选择剧集。"));
        return false;
    }
    auto shot = std::find_if(episode->shots.begin(), episode->shots.end(),
        [&shotId](const ShotDraft& item) { return item.id == shotId; });
    const auto asset = std::find_if(m_draft.mediaAssets.cbegin(), m_draft.mediaAssets.cend(),
        [&assetId](const MediaAssetDraft& item) { return item.id == assetId; });
    if (shot == episode->shots.end() || asset == m_draft.mediaAssets.cend()
        || !isShotMediaUsage(asset->mediaType, usage)) {
        setError(QStringLiteral("镜头、媒体素材或用途不存在或无效。"));
        return false;
    }
    const auto link = std::find_if(shot->mediaAssets.begin(), shot->mediaAssets.end(),
        [&assetId](const ShotMediaLinkDraft& item) { return item.assetId == assetId; });
    if (linked) {
        if (link == shot->mediaAssets.end()) {
            shot->mediaAssets.append(ShotMediaLinkDraft{
                assetId, usage, static_cast<int>(shot->mediaAssets.size())});
        } else if (link->usage == usage) {
            return true;
        } else {
            link->usage = usage;
        }
    } else {
        if (link == shot->mediaAssets.end()) {
            return true;
        }
        shot->mediaAssets.erase(link);
        for (qsizetype index = 0; index < shot->mediaAssets.size(); ++index) {
            shot->mediaAssets[index].sortOrder = static_cast<int>(index);
        }
    }
    shot->contentStatus = QStringLiteral("draft");
    invalidateConfirmation(episode);
    clearError();
    markDraftChanged();
    return true;
}

} // namespace sceneforge::project
