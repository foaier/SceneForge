#include "editsequencestructure.h"
#include "projectcontroller.h"

#include "biblecatalog.h"
#include "aibiblecandidateapplier.h"
#include "aibibleupdatecandidateapplier.h"
#include "aibatchscriptcandidateapplier.h"
#include "aiprojectscriptcandidateapplier.h"
#include "projectpackageservice.h"
#include "projectlifecycleservice.h"
#include "scriptcatalog.h"
#include "scriptcandidatecodec.h"
#include "../ai/aivideotaskrecordcodec.h"

#include <QDateTime>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSettings>
#include <QSet>
#include <QUuid>
#include <QVariantMap>
#include <QVector>

#include <algorithm>
#include <utility>

namespace sceneforge::project {
namespace {

QString composeScriptText(const QList<ScriptBlockDraft>& blocks)
{
    QStringList textParts;
    for (const ScriptBlockDraft& block : blocks) {
        textParts.append(block.text);
    }
    const auto text = textParts.join(QLatin1Char('\n'));
    // 空白场次也可复制；合并结果不能作为 SQL NULL 写入正文。
    return text.isNull() ? QStringLiteral("") : text;
}

QString scriptVersionText(const QList<ScriptBlockDraft>& blocks)
{
    return composeScriptText(blocks);
}

bool isScriptRewriteOperation(const QString& operation)
{
    static const QSet<QString> operations{
        QStringLiteral("script_rewrite"), QStringLiteral("script_compress"),
        QStringLiteral("script_expand"), QStringLiteral("script_polish"),
        QStringLiteral("script_style_adjust")};
    return operations.contains(operation);
}

bool hasScriptCandidateEnvelope(const QString& candidateText)
{
    return QJsonDocument::fromJson(candidateText.toUtf8()).object()
               .value(QStringLiteral("format")).toString()
           == QStringLiteral("sceneforge.script-candidates.v1");
}

QString scriptBlockManifestFingerprint(const QJsonObject& manifest)
{
    const QByteArray serializedBlocks = QJsonDocument(
        manifest.value(QStringLiteral("targetScriptBlocks")).toArray())
                                            .toJson(QJsonDocument::Compact);
    return QString::fromLatin1(QCryptographicHash::hash(
        serializedBlocks, QCryptographicHash::Sha256).toHex());
}

bool scriptBlockMatchesManifest(const ScriptBlockDraft& block,
                                const QJsonObject& manifest)
{
    const QString expectedHash = manifest.value(
        QStringLiteral("targetContentSha256")).toString();
    const QString currentHash = QString::fromLatin1(QCryptographicHash::hash(
        block.text.toUtf8(), QCryptographicHash::Sha256).toHex());
    if (expectedHash.isEmpty() || expectedHash != currentHash) {
        return false;
    }
    if (manifest.contains(QStringLiteral("targetBlockType"))
        && manifest.value(QStringLiteral("targetBlockType")).toString() != block.blockType) {
        return false;
    }
    if (manifest.contains(QStringLiteral("targetSceneId"))
        && manifest.value(QStringLiteral("targetSceneId")).toString() != block.sceneId) {
        return false;
    }
    return !manifest.contains(QStringLiteral("targetSortOrder"))
           || manifest.value(QStringLiteral("targetSortOrder")).toInt(-1) == block.sortOrder;
}

QString createLineDiff(const QString& before, const QString& after)
{
    const QStringList oldLines = before.split(QLatin1Char('\n'));
    const QStringList newLines = after.split(QLatin1Char('\n'));
    if (oldLines.size() > 500 || newLines.size() > 500) {
        return QStringLiteral("文本较长，已简化显示全文差异。\n\n--- 旧版本 ---\n")
               + before + QStringLiteral("\n\n+++ 新版本 +++\n") + after;
    }

    QVector<QVector<int>> lcs(oldLines.size() + 1,
                              QVector<int>(newLines.size() + 1, 0));
    for (qsizetype oldIndex = oldLines.size() - 1; oldIndex >= 0; --oldIndex) {
        for (qsizetype newIndex = newLines.size() - 1; newIndex >= 0; --newIndex) {
            lcs[oldIndex][newIndex] = oldLines[oldIndex] == newLines[newIndex]
                                          ? lcs[oldIndex + 1][newIndex + 1] + 1
                                          : std::max(lcs[oldIndex + 1][newIndex],
                                                     lcs[oldIndex][newIndex + 1]);
        }
    }

    QStringList diff;
    qsizetype oldIndex = 0;
    qsizetype newIndex = 0;
    while (oldIndex < oldLines.size() || newIndex < newLines.size()) {
        if (oldIndex < oldLines.size() && newIndex < newLines.size()
            && oldLines[oldIndex] == newLines[newIndex]) {
            diff.append(QStringLiteral("  ") + oldLines[oldIndex]);
            ++oldIndex;
            ++newIndex;
        } else if (oldIndex < oldLines.size()
                   && (newIndex == newLines.size()
                       || lcs[oldIndex + 1][newIndex] >= lcs[oldIndex][newIndex + 1])) {
            diff.append(QStringLiteral("- ") + oldLines[oldIndex]);
            ++oldIndex;
        } else {
            diff.append(QStringLiteral("+ ") + newLines[newIndex]);
            ++newIndex;
        }
    }
    return diff.join(QLatin1Char('\n'));
}

void normalizeScriptBlockOrder(QList<ScriptBlockDraft>* blocks)
{
    std::stable_sort(blocks->begin(), blocks->end(),
              [](const ScriptBlockDraft& left, const ScriptBlockDraft& right) {
                  return left.sortOrder < right.sortOrder;
              });
    for (qsizetype index = 0; index < blocks->size(); ++index) {
        (*blocks)[index].sortOrder = static_cast<int>(index);
    }
}

} // namespace
ProjectController::ProjectController(QObject* parent, platform::TrashOperation trashOperation)
    : QObject(parent)
{
    initializePackageRestoreJob();
    initializePackageRestorePreviewJob();
    initializePackageCreateJob();
    initializePackagePreviewJob();
    initializeRemovalBackupJob();
    initializeRemovalPreviewJob();
    initializeProjectRemovalJob(std::move(trashOperation));
    initializeProjectDuplicateJob();
    connect(this, &ProjectController::projectChanged, this, [this, previous = QStringList{}]() mutable {
        const QStringList current{currentProjectId(), currentProjectPath(), currentProjectName(), currentProjectType()};
        // 保存状态也使用项目通知；仅身份或元数据变化使结构预览过期，正文修改由 markDraftChanged 计数。
        if (current != previous) { previous = current; ++m_structureRevision; }
    });
    m_autosaveTimer.setSingleShot(true);
    m_autosaveTimer.setInterval(700);
    connect(&m_autosaveTimer, &QTimer::timeout,
            this, &ProjectController::saveDraftNow);
    connect(this, &ProjectController::projectChanged,
            this, &ProjectController::cancelPackageRestorePreview);
    connect(this, &ProjectController::libraryChanged,
            this, &ProjectController::cancelPackageRestorePreview);
    connect(this, &ProjectController::draftChanged,
            this, &ProjectController::cancelProjectPackagePreview);
    connect(this, &ProjectController::projectChanged,
            this, &ProjectController::cancelProjectPackagePreview);

    QSettings settings;
    const QString savedRoot = settings.value(QStringLiteral("library/root")).toString();
    if (!savedRoot.isEmpty()) {
        QString error;
        if (m_repository.setLibraryRoot(savedRoot, &error)) {
            refreshProjects();
        } else {
            setError(error);
        }
    }
}

QString ProjectController::libraryRoot() const
{
    return m_repository.libraryRoot();
}

QVariantList ProjectController::projects() const
{
    return m_projects;
}

QVariantMap ProjectController::projectRemovalPreview() const
{
    auto preview = m_projectRemovalPreview;
    if (!preview.isEmpty()) preview.insert(QStringLiteral("backupNeedsReview"), m_removalBackupNeedsReview);
    return preview;
}

QStringList ProjectController::libraryIssues() const
{
    return m_libraryIssues;
}

bool ProjectController::hasOpenProject() const
{
    return m_repository.hasOpenProject();
}

QString ProjectController::currentProjectId() const
{
    return m_repository.currentProject().id;
}

QString ProjectController::currentProjectName() const
{
    return m_repository.currentProject().name;
}

QString ProjectController::currentProjectPath() const
{
    return m_repository.currentProject().path;
}

QString ProjectController::currentProjectType() const
{
    return m_repository.currentProject().projectType;
}

QString ProjectController::currentProjectContentStatus() const
{
    return hasOpenProject() ? m_draft.contentStatus : m_repository.currentProject().contentStatus;
}

QVariantList ProjectController::episodes() const
{
    QVariantList result;
    for (const EpisodeDraft& episode : m_draft.episodes) {
        QVariantMap item;
        item.insert(QStringLiteral("id"), episode.id);
        item.insert(QStringLiteral("title"), episode.title);
        item.insert(QStringLiteral("sortOrder"), episode.sortOrder);
        item.insert(QStringLiteral("contentStatus"), episode.contentStatus);
        item.insert(QStringLiteral("sceneCount"), episode.scenes.size());
        item.insert(QStringLiteral("selected"), episode.id == m_selectedEpisodeId);
        result.append(item);
    }
    return result;
}

QString ProjectController::currentEpisodeId() const
{
    const EpisodeDraft* episode = selectedEpisode();
    return episode == nullptr ? QString() : episode->id;
}

QString ProjectController::currentEpisodeTitle() const
{
    const EpisodeDraft* episode = selectedEpisode();
    return episode == nullptr ? QString() : episode->title;
}

QString ProjectController::currentEpisodeContentStatus() const
{
    const EpisodeDraft* episode = selectedEpisode();
    return episode == nullptr ? QString() : episode->contentStatus;
}

QVariantMap ProjectController::currentEpisodeBrief() const
{
    QVariantMap result;
    const EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        return result;
    }
    result.insert(QStringLiteral("description"), episode->brief.description);
    result.insert(QStringLiteral("storySynopsis"), episode->brief.storySynopsis);
    result.insert(QStringLiteral("genre"), episode->brief.genre);
    result.insert(QStringLiteral("theme"), episode->brief.theme);
    result.insert(QStringLiteral("centralConflict"), episode->brief.centralConflict);
    result.insert(QStringLiteral("characterRelationships"), episode->brief.characterRelationships);
    result.insert(QStringLiteral("endingDirection"), episode->brief.endingDirection);
    result.insert(QStringLiteral("episodeOutline"), episode->brief.episodeOutline);
    result.insert(QStringLiteral("sceneOutline"), episode->brief.sceneOutline);
    result.insert(QStringLiteral("targetAudience"), episode->brief.targetAudience);
    result.insert(QStringLiteral("tone"), episode->brief.tone);
    result.insert(QStringLiteral("targetDuration"), episode->brief.targetDuration);
    result.insert(QStringLiteral("language"), episode->brief.language);
    result.insert(QStringLiteral("platformDirection"), episode->brief.platformDirection);
    result.insert(QStringLiteral("requiredElements"), episode->brief.requiredElements);
    result.insert(QStringLiteral("forbiddenElements"), episode->brief.forbiddenElements);
    return result;
}

QVariantMap ProjectController::currentProjectStory() const
{
    return {
        {QStringLiteral("theme"), m_draft.brief.theme},
        {QStringLiteral("storySynopsis"), m_draft.brief.storySynopsis},
        {QStringLiteral("centralConflict"), m_draft.brief.centralConflict},
        {QStringLiteral("characterRelationships"), m_draft.brief.characterRelationships},
        {QStringLiteral("endingDirection"), m_draft.brief.endingDirection},
        {QStringLiteral("episodeOutline"), m_draft.brief.episodeOutline},
        {QStringLiteral("sceneOutline"), m_draft.brief.sceneOutline}
    };
}

QVariantList ProjectController::scenes() const
{
    QVariantList result;
    const EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        return result;
    }
    for (const SceneDraft& scene : episode->scenes) {
        QVariantMap item;
        item.insert(QStringLiteral("id"), scene.id);
        item.insert(QStringLiteral("title"), scene.title);
        item.insert(QStringLiteral("goal"), scene.goal);
        item.insert(QStringLiteral("conflictOrTurn"), scene.conflictOrTurn);
        item.insert(QStringLiteral("targetDurationSeconds"), scene.targetDurationSeconds);
        item.insert(QStringLiteral("breakdown"), sceneBreakdownToJson(scene.breakdown).toVariantMap());
        item.insert(QStringLiteral("bibleItemIds"), scene.bibleItemIds);
        item.insert(QStringLiteral("sortOrder"), scene.sortOrder);
        item.insert(QStringLiteral("contentStatus"), scene.contentStatus);
        result.append(item);
    }
    return result;
}

QVariantList ProjectController::allScenes() const
{
    QVariantList result;
    for (const EpisodeDraft& episode : m_draft.episodes) {
        for (const SceneDraft& scene : episode.scenes) {
            result.append(QVariantMap{
                {QStringLiteral("id"), scene.id},
                {QStringLiteral("title"), scene.title},
                {QStringLiteral("episodeId"), episode.id},
                {QStringLiteral("episodeTitle"), episode.title},
                {QStringLiteral("sortOrder"), scene.sortOrder}
            });
        }
    }
    return result;
}

QVariantList ProjectController::scriptBlocks() const
{
    QVariantList result;
    const EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        return result;
    }
    for (const ScriptBlockDraft& block : episode->scriptBlocks) {
        result.append(QVariantMap{
            {QStringLiteral("id"), block.id},
            {QStringLiteral("sceneId"), block.sceneId},
            {QStringLiteral("blockType"), block.blockType},
            {QStringLiteral("text"), block.text},
            {QStringLiteral("contentStatus"), block.contentStatus},
            {QStringLiteral("sortOrder"), block.sortOrder}
        });
    }
    return result;
}

QVariantList ProjectController::shots() const
{
    QVariantList result;
    const EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        return result;
    }
    for (const ShotDraft& shot : episode->shots) {
        QVariantList mediaLinks;
        for (const ShotMediaLinkDraft& link : shot.mediaAssets) {
            const auto asset = std::find_if(m_draft.mediaAssets.cbegin(),
                m_draft.mediaAssets.cend(), [&link](const MediaAssetDraft& value) {
                    return value.id == link.assetId;
                });
            if (asset == m_draft.mediaAssets.cend()) {
                continue;
            }
            const QFileInfo fileInfo(QDir(currentProjectPath()).filePath(asset->relativePath));
            mediaLinks.append(QVariantMap{
                {QStringLiteral("assetId"), link.assetId},
                {QStringLiteral("usage"), link.usage},
                {QStringLiteral("sortOrder"), link.sortOrder},
                {QStringLiteral("mediaType"), asset->mediaType},
                {QStringLiteral("sourceName"), asset->sourceName},
                {QStringLiteral("format"), asset->format},
                {QStringLiteral("fileSize"), asset->fileSize},
                {QStringLiteral("sha256"), asset->sha256},
                {QStringLiteral("rightsStatus"), asset->rightsStatus},
                {QStringLiteral("available"), fileInfo.isFile()
                    && fileInfo.size() == asset->fileSize}
            });
        }
        result.append(QVariantMap{
            {QStringLiteral("id"), shot.id},
            {QStringLiteral("sceneId"), shot.sceneId},
            {QStringLiteral("sortOrder"), shot.sortOrder},
            {QStringLiteral("title"), shot.title},
            {QStringLiteral("description"), shot.description},
            {QStringLiteral("design"), shotDesignToJson(shot.design).toVariantMap()},
            {QStringLiteral("contentStatus"), shot.contentStatus},
            {QStringLiteral("workflowStatus"), shot.workflowStatus},
            {QStringLiteral("scriptBlockIds"), shot.scriptBlockIds},
            {QStringLiteral("bibleItemIds"), shot.bibleItemIds},
            {QStringLiteral("mediaAssets"), mediaLinks},
            {QStringLiteral("designCandidates"), shotDesignCandidatesToJson(shot.designCandidates).toVariantList()}
        });
    }
    return result;
}

QVariantList ProjectController::mediaAssets() const
{
    QVariantList result;
    for (const MediaAssetDraft& asset : m_draft.mediaAssets) {
        const QFileInfo fileInfo(QDir(currentProjectPath()).filePath(asset.relativePath));
        int linkedShotCount = 0;
        for (const EpisodeDraft& episode : m_draft.episodes) {
            for (const ShotDraft& shot : episode.shots) {
                if (std::any_of(shot.mediaAssets.cbegin(), shot.mediaAssets.cend(),
                    [&asset](const ShotMediaLinkDraft& link) {
                        return link.assetId == asset.id;
                    })) {
                    ++linkedShotCount;
                }
            }
        }
        result.append(QVariantMap{
            {QStringLiteral("id"), asset.id},
            {QStringLiteral("mediaType"), asset.mediaType},
            {QStringLiteral("sourceName"), asset.sourceName},
            {QStringLiteral("relativePath"), asset.relativePath},
            {QStringLiteral("format"), asset.format},
            {QStringLiteral("sha256"), asset.sha256},
            {QStringLiteral("fileSize"), asset.fileSize},
            {QStringLiteral("sourceType"), asset.sourceType},
            {QStringLiteral("rightsStatus"), asset.rightsStatus},
            {QStringLiteral("createdAt"), asset.createdAt},
            {QStringLiteral("available"), fileInfo.isFile()
                && fileInfo.size() == asset.fileSize},
            {QStringLiteral("linkedShotCount"), linkedShotCount}
        });
    }
    return result;
}

QVariantList ProjectController::visualReferences() const
{
    QVariantList result;
    const EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        return result;
    }
    for (const VisualReferenceDraft& reference : episode->visualReferences) {
        result.append(QVariantMap{
            {QStringLiteral("id"), reference.id},
            {QStringLiteral("title"), reference.title},
            {QStringLiteral("description"), reference.description},
            {QStringLiteral("usage"), reference.usage},
            {QStringLiteral("sceneId"), reference.sceneId},
            {QStringLiteral("shotIds"), reference.shotIds},
            {QStringLiteral("bibleItemIds"), reference.bibleItemIds},
            {QStringLiteral("assets"), reference.assets}
        });
    }
    return result;
}

QVariantList ProjectController::scriptVersions() const
{
    QVariantList result;
    const EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        return result;
    }
    for (const ScriptVersionDraft& version : episode->scriptVersions) {
        const QList<ScriptBlockDraft>* sourceBlocks = &episode->scriptBlocks;
        QString sourceLanguage = episode->brief.language;
        if (!version.sourceVersionId.isEmpty()) {
            const auto sourceVersion = std::find_if(
                episode->scriptVersions.cbegin(), episode->scriptVersions.cend(),
                [&version](const ScriptVersionDraft& candidate) {
                    return candidate.id == version.sourceVersionId;
                });
            if (sourceVersion != episode->scriptVersions.cend()) {
                sourceBlocks = &sourceVersion->blocks;
                sourceLanguage = sourceVersion->language;
            }
        }
        QVariantList blocks;
        for (const ScriptBlockDraft& block : version.blocks) {
            QString sourceText;
            for (const ScriptBlockDraft& sourceBlock : *sourceBlocks) {
                if (sourceBlock.sortOrder == block.sortOrder) {
                    sourceText = sourceBlock.text;
                    break;
                }
            }
            blocks.append(QVariantMap{
                {QStringLiteral("id"), block.id},
                {QStringLiteral("sceneId"), block.sceneId},
                {QStringLiteral("blockType"), block.blockType},
                {QStringLiteral("text"), block.text},
                {QStringLiteral("sourceText"), sourceText},
                {QStringLiteral("sourceLanguage"), sourceLanguage},
                {QStringLiteral("contentStatus"), block.contentStatus},
                {QStringLiteral("sortOrder"), block.sortOrder}
            });
        }
        result.append(QVariantMap{
            {QStringLiteral("id"), version.id},
            {QStringLiteral("language"), version.language},
            {QStringLiteral("versionType"), version.versionType},
            {QStringLiteral("contentStatus"), version.contentStatus},
            {QStringLiteral("sourceVersionId"), version.sourceVersionId},
            {QStringLiteral("text"), scriptVersionText(version.blocks)},
            {QStringLiteral("blocks"), blocks}
        });
    }
    return result;
}

QVariantMap ProjectController::qualityReport() const
{
    return m_qualityReport;
}

QVariantList ProjectController::storyImpacts() const
{
    return m_storyImpacts;
}

QVariantList ProjectController::aiGenerationTasks() const
{
    QVariantList result;
    result.reserve(m_draft.aiGenerationTasks.size());
    for (const AiGenerationTaskDraft& task : m_draft.aiGenerationTasks) {
        const QJsonObject manifest = QJsonDocument::fromJson(
            task.contextManifestJson.toUtf8()).object();
        result.append(QVariantMap{
            {QStringLiteral("id"), task.id},
            {QStringLiteral("operation"), task.operation},
            {QStringLiteral("targetType"), task.targetType},
            {QStringLiteral("targetId"), task.targetId},
            {QStringLiteral("targetTitle"), task.targetTitle},
            {QStringLiteral("serviceId"), task.serviceId},
            {QStringLiteral("serviceName"), task.serviceName},
            {QStringLiteral("endpoint"), task.endpoint},
            {QStringLiteral("model"), task.model},
            {QStringLiteral("networkScope"), manifest.value(
                 QStringLiteral("networkScope")).toString()},
            {QStringLiteral("dataHandlingNote"), manifest.value(
                 QStringLiteral("dataHandlingNote")).toString()},
            {QStringLiteral("status"), task.status},
            {QStringLiteral("contextManifestJson"), task.contextManifestJson},
            {QStringLiteral("systemInstruction"), task.systemInstruction},
            {QStringLiteral("requestText"), task.requestText},
            {QStringLiteral("candidateText"), task.candidateText},
            {QStringLiteral("errorCategory"), task.errorCategory},
            {QStringLiteral("errorMessage"), task.errorMessage},
            {QStringLiteral("usage"), task.usage},
            {QStringLiteral("createdAt"), task.createdAt},
            {QStringLiteral("updatedAt"), task.updatedAt}
        });
    }
    return result;
}

bool ProjectController::scriptTextEditable() const
{
    const EpisodeDraft* episode = selectedEpisode();
    return episode == nullptr || episode->scriptBlocks.size() <= 1
           && (episode->scriptBlocks.isEmpty()
               || episode->scriptBlocks.first().blockType
                      == QStringLiteral("unstructured_text"));
}

QVariantList ProjectController::bibleItems() const
{
    QVariantList result;
    const EpisodeDraft* episode = selectedEpisode();
    QList<BibleItemDraft> sortedItems = m_draft.bibleItems;
    std::sort(sortedItems.begin(), sortedItems.end(),
              [](const BibleItemDraft& left,
                 const BibleItemDraft& right) {
                  const int nameOrder = QString::compare(left.name, right.name,
                                                         Qt::CaseInsensitive);
                  return nameOrder == 0 ? left.id < right.id : nameOrder < 0;
              });
    for (const BibleItemDraft& bibleItem : sortedItems) {
        QVariantMap item;
        item.insert(QStringLiteral("id"), bibleItem.id);
        item.insert(QStringLiteral("itemType"), bibleItem.itemType);
        item.insert(QStringLiteral("name"), bibleItem.name);
        item.insert(QStringLiteral("description"), bibleItem.description);
        item.insert(QStringLiteral("contentStatus"), bibleItem.contentStatus);
        item.insert(QStringLiteral("certaintyStatus"), bibleItem.certaintyStatus);
        item.insert(QStringLiteral("details"), bibleItem.details);
        QVariantList references;
        for (const BibleItemDraft::Reference& reference : bibleItem.references) {
            references.append(QVariantMap{
                {QStringLiteral("source"), reference.source},
                {QStringLiteral("purpose"), reference.purpose}
            });
        }
        item.insert(QStringLiteral("references"), references);
        item.insert(QStringLiteral("referenced"),
                    episode != nullptr && episode->bibleItemIds.contains(bibleItem.id));
        result.append(item);
    }
    return result;
}

QVariantList ProjectController::projectHistory() const
{
    return m_projectHistory;
}

QVariantList ProjectController::episodeHistory() const
{
    return m_episodeHistory;
}

QVariantList ProjectController::storyboardVersions() const
{
    return m_storyboardVersions;
}

QString ProjectController::operationMessage() const
{
    return m_operationMessage;
}

QString ProjectController::lastSavedAt() const
{
    const QDateTime lastSaved = m_repository.currentProject().lastSavedAt;
    return lastSaved.isValid()
               ? lastSaved.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))
               : QStringLiteral("暂无保存记录");
}

QString ProjectController::briefDescription() const
{
    return m_draft.brief.description;
}

QString ProjectController::briefGenre() const
{
    return m_draft.brief.genre;
}

QString ProjectController::briefTheme() const
{
    return m_draft.brief.theme;
}

QString ProjectController::briefTargetAudience() const
{
    return m_draft.brief.targetAudience;
}

QString ProjectController::briefTone() const
{
    return m_draft.brief.tone;
}

QString ProjectController::briefTargetDuration() const
{
    return m_draft.brief.targetDuration;
}

QString ProjectController::briefLanguage() const
{
    return m_draft.brief.language;
}

QString ProjectController::briefPlatformDirection() const
{
    return m_draft.brief.platformDirection;
}

QString ProjectController::briefRequiredElements() const
{
    return m_draft.brief.requiredElements;
}

QString ProjectController::briefForbiddenElements() const
{
    return m_draft.brief.forbiddenElements;
}

QString ProjectController::scriptText() const
{
    const EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        return {};
    }
    if (episode->scriptBlocks.isEmpty()) {
        return episode->scriptText;
    }
    return composeScriptText(episode->scriptBlocks);
}

QString ProjectController::saveStatus() const
{
    switch (m_saveState) {
    case SaveState::Closed:
        return QStringLiteral("closed");
    case SaveState::Saved:
        return QStringLiteral("saved");
    case SaveState::Saving:
        return QStringLiteral("saving");
    case SaveState::Unsaved:
        return QStringLiteral("unsaved");
    case SaveState::Failed:
        return QStringLiteral("failed");
    }
    return QStringLiteral("closed");
}

QString ProjectController::saveStatusLabel() const
{
    switch (m_saveState) {
    case SaveState::Closed:
        return QStringLiteral("未打开作品");
    case SaveState::Saved:
        return QStringLiteral("已保存");
    case SaveState::Saving:
        return QStringLiteral("保存中…");
    case SaveState::Unsaved:
        return QStringLiteral("有未保存修改");
    case SaveState::Failed:
        return QStringLiteral("保存失败，修改仍未保存");
    }
    return QStringLiteral("未打开作品");
}

QString ProjectController::errorMessage() const
{
    return m_errorMessage;
}

bool ProjectController::aiGenerationBusy() const
{
    return !m_activeAiGenerators.isEmpty();
}

void ProjectController::setAiGenerationActive(QObject* source, bool active)
{
    if (!source || m_activeAiGenerators.contains(source) == active) return;
    if (active) {
        m_activeAiGenerators.insert(source, connect(source, &QObject::destroyed, this, [this, source] {
            m_activeAiGenerators.remove(source);
            emit aiGenerationActivityChanged();
        }));
    } else {
        disconnect(m_activeAiGenerators.take(source));
    }
    emit aiGenerationActivityChanged();
}

bool ProjectController::ensureNoAiGeneration()
{
    if (!aiGenerationBusy()) return true;
    setError(QStringLiteral("AI 生成仍在进行，请等待完成或在对应任务中取消后，再关闭或切换作品。"));
    return false;
}

bool ProjectController::setLibraryRoot(const QString& path)
{
    if (!ensureNoAiGeneration()) return false;
    if (!ensureNoPackageTask()) return false;
    clearError();
    if (hasOpenProject()) {
        setError(QStringLiteral("请先关闭当前作品，再更改资料库目录。"));
        return false;
    }

    QString error;
    if (!m_repository.setLibraryRoot(path, &error)) {
        setError(error);
        return false;
    }

    QSettings settings;
    settings.setValue(QStringLiteral("library/root"), m_repository.libraryRoot());
    refreshProjects();
    return true;
}

bool ProjectController::setLibraryRootUrl(const QUrl& url)
{
    return setLibraryRoot(url.toLocalFile());
}

void ProjectController::refreshProjects()
{
    QStringList issues;
    const QList<ProjectInfo> listed = m_repository.listProjects(&issues);
    m_projects.clear();
    for (const ProjectInfo& project : listed) {
        QVariantMap item;
        item.insert(QStringLiteral("id"), project.id);
        item.insert(QStringLiteral("name"), project.name);
        item.insert(QStringLiteral("path"), project.path);
        item.insert(QStringLiteral("archived"), project.archived);
        m_projects.append(item);
    }
    m_libraryIssues = issues;
    emit libraryChanged();
}

bool ProjectController::createProject(const QString& name,
                                      const QString& initialDescription,
                                      const QString& projectType,
                                      const QString& templateId)
{
    if (!ensureNoAiGeneration()) return false;
    if (!ensureNoPackageTask()) return false;
    clearError();
    QString idea = initialDescription.trimmed();
    if (idea.isNull()) {
        idea = QStringLiteral("");
    }
    QString projectName = name.trimmed();
    if (projectName.isEmpty()) {
        projectName = idea.isEmpty()
                          ? QStringLiteral("未命名作品")
                          : idea.left(24);
    }

    ProjectInfo project;
    QString error;
    if (!m_repository.createProject(projectName, idea, projectType, &project, &error)) {
        setError(error);
        return false;
    }

    m_draft = {};
    m_draft.brief.description = idea;
    if (!m_repository.loadDraft(&m_draft, &error)) {
        m_repository.closeProject();
        setError(error);
        return false;
    }
    m_selectedEpisodeId = m_draft.episodes.first().id;
    m_draft.contentStatus = project.contentStatus;
    if (templateId == QStringLiteral("basic_structure")) {
        const auto addSuggestedScenes = [](EpisodeDraft& episode) {
            const QStringList titles = {
                QStringLiteral("开场（结构建议）"),
                QStringLiteral("主要冲突（结构建议）"),
                QStringLiteral("转折或推进（结构建议）"),
                QStringLiteral("结尾（结构建议）")
            };
            for (const QString& title : titles) {
                SceneDraft scene;
                scene.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
                scene.sortOrder = episode.scenes.size();
                scene.title = title;
                scene.contentStatus = QStringLiteral("suggestion");
                episode.scenes.append(scene);
            }
            episode.contentStatus = QStringLiteral("suggestion");
        };
        m_draft.brief.description = QStringLiteral("");
        if (projectType == QStringLiteral("series")) {
            for (int index = 0; index < 3; ++index) {
                if (index > 0) {
                    EpisodeDraft episode;
                    episode.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
                    episode.title = QStringLiteral("第 %1 集").arg(index + 1);
                    episode.sortOrder = index;
                    episode.brief.language = QStringLiteral("中文");
                    m_draft.episodes.append(episode);
                }
                addSuggestedScenes(m_draft.episodes[index]);
            }
        } else {
            addSuggestedScenes(m_draft.episodes.first());
        }
        QString saveError;
        if (m_repository.saveDraft(m_draft, &saveError)) {
            setSaveState(SaveState::Saved);
        } else {
            markSaveFailed(saveError);
        }
    } else {
        setSaveState(SaveState::Saved);
    }
    emit draftChanged();
    emit projectChanged();
    emit episodeChanged();
    refreshHistory();
    refreshStoryImpacts();
    refreshProjects();
    return true;
}

bool ProjectController::openProject(const QString& projectPath)
{
    if (!ensureNoAiGeneration()) return false;
    if (!ensureNoPackageTask()) return false;
    clearError();
    setOperationMessage({});
    m_qualityReport.clear();
    emit qualityReportChanged();
    ProjectInfo project;
    QString error;
    if (!m_repository.openProject(projectPath, &project, &error)) {
        setError(error);
        return false;
    }
    if (!m_repository.loadDraft(&m_draft, &error)) {
        m_repository.closeProject();
        m_draft = {};
        m_selectedEpisodeId.clear();
        setError(error);
        emit projectChanged();
        return false;
    }

    bool recoveredTask = false;
    for (AiGenerationTaskDraft& task : m_draft.aiGenerationTasks) {
        if (task.status == QStringLiteral("running")
            || (task.operation == QStringLiteral("video_generate")
                && task.status == QStringLiteral("queued"))) {
            task.status = QStringLiteral("interrupted");
            task.errorCategory = QStringLiteral("interrupted");
            task.errorMessage = QStringLiteral(
                "应用关闭前任务未完成；服务端是否已处理请求无法确认。可在复核后创建新尝试。");
            task.updatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
            recoveredTask = true;
        }
    }
    // 批次排队项没有独立网络请求；应用关闭后不能留在待确认状态冒充可自动续跑。
    for (const AiGenerationTaskDraft& parent : std::as_const(m_draft.aiGenerationTasks)) {
        if (parent.operation != QStringLiteral("video_generate")
            || parent.status != QStringLiteral("interrupted")) continue;
        const QJsonObject manifest = QJsonDocument::fromJson(
            parent.contextManifestJson.toUtf8()).object();
        ai::AiVideoTaskMetadata metadata;
        if (!ai::AiVideoTaskRecordCodec::decodeTaskMetadata(
                manifest.value(QStringLiteral("videoTask")).toObject(), parent.targetType,
                parent.targetId, &metadata) || metadata.kind != QStringLiteral("batch")) continue;
        for (const QString& childId : metadata.childTaskIds) {
            auto child = std::find_if(m_draft.aiGenerationTasks.begin(),
                m_draft.aiGenerationTasks.end(), [&childId](const AiGenerationTaskDraft& value) {
                    return value.id == childId;
                });
            if (child == m_draft.aiGenerationTasks.end()
                || child->status != QStringLiteral("awaiting_confirmation")) continue;
            child->status = QStringLiteral("interrupted");
            child->errorCategory = QStringLiteral("batch_interrupted");
            child->errorMessage = QStringLiteral(
                "所属批次在应用关闭时中断；此镜头尚未确认已发送，请单独复核后重试。");
            child->updatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
            recoveredTask = true;
        }
    }

    m_selectedEpisodeId = m_draft.episodes.first().id;
    setSaveState(SaveState::Saved);
    if (recoveredTask) {
        markDraftChanged();
        persistDraftImmediately();
    }
    emit draftChanged();
    emit aiGenerationTasksChanged();
    emit projectChanged();
    emit episodeChanged();
    refreshHistory();
    refreshStoryImpacts();
    QFile packageNotice(QDir(project.path).filePath(
        QStringLiteral(".sceneforge-package-notice.txt")));
    if (packageNotice.open(QIODevice::ReadOnly) && packageNotice.size() <= 16000) {
        const QString notice = QString::fromUtf8(packageNotice.readAll()).trimmed();
        if (!notice.isEmpty()) {
            setOperationMessage(QStringLiteral("资料包范围提示（恢复时记录；当前原件可在导入记录中核验）：") + notice);
        }
    }
    return true;
}

bool ProjectController::renameProject(const QString& name)
{
    if (!ensureNoPackageTask()) return false;
    QString error;
    if (!m_repository.renameProject(name, &error)) {
        setError(error);
        return false;
    }
    clearError();
    refreshProjects();
    emit projectChanged();
    return true;
}

bool ProjectController::closeProject()
{
    if (!ensureNoAiGeneration()) return false;
    if (!ensureNoPackageTask()) return false;
    clearError();
    if (m_saveState == SaveState::Unsaved || m_saveState == SaveState::Saving
        || m_saveState == SaveState::Failed) {
        setError(QStringLiteral("当前作品仍有未保存内容，请先完成保存或重试保存。"));
        return false;
    }
    if (!hasOpenProject()) {
        return true;
    }

    m_autosaveTimer.stop();
    m_repository.closeProject();
    m_draft = {};
    m_qualityReport.clear();
    m_selectedEpisodeId.clear();
    m_projectHistory.clear();
    m_episodeHistory.clear();
    m_storyboardVersions.clear();
    m_storyImpacts.clear();
    setSaveState(SaveState::Closed);
    emit draftChanged();
    emit projectChanged();
    emit episodeChanged();
    emit historyChanged();
    emit qualityReportChanged();
    emit storyImpactsChanged();
    emit aiGenerationTasksChanged();
    refreshProjects();
    return true;
}

bool ProjectController::createProjectPackage(const QString& parentDirectory,
                                             bool includeMedia)
{
    return createProjectPackageWithOptions(
        parentDirectory, {{QStringLiteral("media"), includeMedia}});
}

bool ProjectController::createProjectPackageWithOptions(const QString& parentDirectory,
                                                        const QVariantMap& options)
{
    if (!ensureNoPackageTask()) return false;
    if (!hasOpenProject()) {
        setError(QStringLiteral("请先打开要打包的作品。"));
        return false;
    }
    if (m_saveState == SaveState::Unsaved || m_saveState == SaveState::Failed) {
        saveDraftNow();
    }
    if (m_saveState != SaveState::Saved) {
        setError(QStringLiteral("请先完成作品保存，再创建资料包。"));
        return false;
    }
    const QString cleanName = currentProjectName().trimmed().replace(
        QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|]")), QStringLiteral("_"));
    const QString packageName = QStringLiteral("SceneForge-%1-%2.sfpackage")
                                    .arg(cleanName.isEmpty() ? QStringLiteral("Project")
                                                             : cleanName,
                                         QDateTime::currentDateTime()
                                             .toString(QStringLiteral("yyyyMMdd-HHmmss")));
    const QString packagePath = QDir(parentDirectory).filePath(packageName);
    const auto option = [&options](const QString& key) {
        return !options.contains(key) || options.value(key).toBool();
    };
    const ProjectPackageContents contents{
        option(QStringLiteral("storyAndScript")),
        option(QStringLiteral("creativeBible")),
        option(QStringLiteral("storyboard")),
        option(QStringLiteral("visualReferences")),
        option(QStringLiteral("versions")),
        option(QStringLiteral("media"))
    };
    QString error;
    if (!ProjectPackageService::createPackage(m_repository.currentProject(), packagePath,
                                              contents, &error)) {
        setError(error);
        return false;
    }
    clearError();
    setOperationMessage(QStringLiteral("资料包已创建：") + packagePath);
    return true;
}

bool ProjectController::restoreProjectPackage(const QString& packagePath)
{
    if (!ensureNoPackageTask()) return false;
    if (hasOpenProject()) {
        setError(QStringLiteral("请先关闭当前作品，再恢复资料包。"));
        return false;
    }
    ProjectInfo restoredProject;
    QString error;
    QString contentsNotice;
    if (!ProjectPackageService::restorePackage(packagePath, libraryRoot(),
                                               &restoredProject, &error, QString(),
                                               &contentsNotice)) {
        setError(error);
        return false;
    }
    clearError();
    refreshProjects();
    setOperationMessage(QStringLiteral("资料包已恢复为独立作品副本：")
                        + restoredProject.name + QStringLiteral("。") + contentsNotice);
    return true;
}

bool ProjectController::duplicateProject(const QString& projectPath)
{
    if (!ensureNoPackageTask()) return false;
    if (hasOpenProject()) {
        setError(QStringLiteral("请先保存并关闭当前作品，再复制作品。"));
        return false;
    }
    ProjectInfo copy;
    QString error;
    QString cleanupWarning;
    if (!ProjectLifecycleService::duplicateProject(libraryRoot(), projectPath, &copy, &error, nullptr, &cleanupWarning)) {
        setError(error);
        return false;
    }
    clearError();
    refreshProjects();
    setOperationMessage(QStringLiteral("已创建独立作品副本：%1。%2").arg(copy.name, cleanupWarning));
    return true;
}

bool ProjectController::setProjectArchived(const QString& projectPath, bool archived)
{
    if (!ensureNoPackageTask()) return false;
    if (hasOpenProject()) {
        setError(QStringLiteral("请先关闭当前作品，再修改归档状态。"));
        return false;
    }
    QString error;
    if (!ProjectLifecycleService::setArchived(libraryRoot(), projectPath, archived, &error)) {
        setError(error);
        return false;
    }
    clearError();
    refreshProjects();
    setOperationMessage(archived ? QStringLiteral("作品已归档，仍可打开查看和编辑。")
                                : QStringLiteral("作品已取消归档。"));
    return true;
}

bool ProjectController::selectEpisode(const QString& episodeId)
{
    const auto found = std::find_if(m_draft.episodes.cbegin(), m_draft.episodes.cend(),
                                    [&episodeId](const EpisodeDraft& episode) {
                                        return episode.id == episodeId;
                                    });
    if (found == m_draft.episodes.cend()) {
        setError(QStringLiteral("所选剧集不存在。"));
        return false;
    }
    if (m_selectedEpisodeId == episodeId) {
        return true;
    }
    m_selectedEpisodeId = episodeId;
    clearError();
    emit episodeChanged();
    emit draftChanged();
    refreshHistory();
    return true;
}

bool ProjectController::createEpisode(const QString& title)
{
    if (!hasOpenProject() || currentProjectType() != QStringLiteral("series")) {
        setError(QStringLiteral("只有多集短剧作品可以新增剧集。"));
        return false;
    }
    EpisodeDraft episode;
    episode.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    episode.sortOrder = m_draft.episodes.size();
    episode.title = title.trimmed();
    if (episode.title.isEmpty()) {
        episode.title = QStringLiteral("第 %1 集").arg(episode.sortOrder + 1);
    }
    episode.brief.language = QStringLiteral("中文");
    ScriptBlockDraft firstBlock;
    firstBlock.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    episode.scriptBlocks.append(firstBlock);
    m_draft.episodes.append(episode);
    m_selectedEpisodeId = episode.id;
    invalidateConfirmation();
    clearError();
    markDraftChanged();
    emit episodeChanged();
    return true;
}

bool ProjectController::renameEpisode(const QString& episodeId, const QString& title)
{
    const auto found = std::find_if(m_draft.episodes.begin(), m_draft.episodes.end(),
                                    [&episodeId](const EpisodeDraft& episode) {
                                        return episode.id == episodeId;
                                    });
    if (found == m_draft.episodes.end()) {
        setError(QStringLiteral("所选剧集不存在。"));
        return false;
    }
    const QString normalized = title.trimmed();
    if (normalized.isEmpty()) {
        setError(QStringLiteral("剧集名称不能为空。"));
        return false;
    }
    if (found->title == normalized) {
        return true;
    }
    found->title = normalized;
    invalidateConfirmation(&*found);
    clearError();
    markDraftChanged();
    emit episodeChanged();
    return true;
}

bool ProjectController::duplicateEpisode(const QString& episodeId)
{
    if (!hasOpenProject() || currentProjectType() != QStringLiteral("series")) {
        setError(QStringLiteral("只有多集短剧作品可以复制剧集。"));
        return false;
    }
    auto found = std::find_if(m_draft.episodes.begin(), m_draft.episodes.end(),
                              [&episodeId](const EpisodeDraft& episode) {
                                  return episode.id == episodeId;
                              });
    if (found == m_draft.episodes.end()) {
        setError(QStringLiteral("所选剧集不存在。"));
        return false;
    }

    EpisodeDraft copy = *found;
    copy.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    copy.title += QStringLiteral("（副本）");
    copy.contentStatus = QStringLiteral("draft");
    QHash<QString, QString> sceneIdMap;
    QHash<QString, QString> blockIdMap;
    QHash<QString, QString> shotIdMap;
    QHash<QString, QString> versionIdMap;
    QHash<QString, QString> versionBlockIdMap;
    for (SceneDraft& scene : copy.scenes) {
        const QString oldId = scene.id;
        scene.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        sceneIdMap.insert(oldId, scene.id);
        scene.contentStatus = QStringLiteral("draft");
    }
    for (ScriptBlockDraft& block : copy.scriptBlocks) {
        const QString oldId = block.id;
        blockIdMap.insert(oldId, QUuid::createUuid().toString(QUuid::WithoutBraces));
        block.id = blockIdMap.value(oldId);
        block.contentStatus = QStringLiteral("draft");
        if (!block.sceneId.isEmpty()) {
            block.sceneId = sceneIdMap.value(block.sceneId);
        }
    }
    for (ShotDraft& shot : copy.shots) {
        const QString oldId = shot.id;
        shot.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        regenerateShotDesignCandidateIds(&shot);
        shotIdMap.insert(oldId, shot.id);
        shot.sceneId = sceneIdMap.value(shot.sceneId);
        shot.contentStatus = QStringLiteral("draft");
        for (QString& blockId : shot.scriptBlockIds) {
            blockId = blockIdMap.value(blockId);
        }
    }
    QHash<QString, QString> visualReferenceIds;
    for (VisualReferenceDraft& reference : copy.visualReferences) {
        const auto oldReferenceId = reference.id;
        reference.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        visualReferenceIds.insert(oldReferenceId, reference.id);
        reference.sceneId = sceneIdMap.value(reference.sceneId);
        for (QString& shotId : reference.shotIds) {
            shotId = shotIdMap.value(shotId);
        }
    }
    // 独立版本也有全作品唯一身份；复制时同时重建其来源关系。
    for (const auto& version : copy.scriptVersions)
        versionIdMap.insert(version.id, QUuid::createUuid().toString(QUuid::WithoutBraces));
    for (auto& version : copy.scriptVersions) {
        const auto oldVersionId = version.id;
        version.id = versionIdMap.value(version.id);
        version.sourceVersionId = versionIdMap.value(version.sourceVersionId);
        for (auto& block : version.blocks) {
            const auto oldId = block.id;
            block.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            versionBlockIdMap.insert(oldVersionId + QLatin1Char('/') + oldId, block.id);
            block.sceneId = sceneIdMap.value(block.sceneId);
        }
    }
    const qsizetype insertIndex = std::distance(m_draft.episodes.begin(), found) + 1;
    copyEpisodeVoiceProfiles(&m_draft, episodeId, copy.id);
    QHash<QString, QString> candidateIds, cueIds;
    const auto dialogueIds = copyEpisodeDialogueLines(&m_draft, episodeId, copy.id, blockIdMap, sceneIdMap, versionIdMap, versionBlockIdMap, shotIdMap, &candidateIds);
    copyEpisodeSoundCues(&m_draft, episodeId, copy.id, sceneIdMap, shotIdMap, &cueIds, &candidateIds);
    const auto subtitleIds = copyEpisodeSubtitles(&m_draft, episodeId, copy.id, dialogueIds, shotIdMap);
    copyEpisodeEditSequences(&m_draft, episodeId, copy.id, shotIdMap, dialogueIds, cueIds, candidateIds, subtitleIds, sceneIdMap, visualReferenceIds);
    m_draft.episodes.insert(insertIndex, copy);
    for (qsizetype index = 0; index < m_draft.episodes.size(); ++index) {
        m_draft.episodes[index].sortOrder = static_cast<int>(index);
    }
    m_selectedEpisodeId = copy.id;
    invalidateConfirmation();
    clearError();
    markDraftChanged();
    emit episodeChanged();
    return true;
}

bool ProjectController::removeEpisode(const QString& episodeId)
{
    if (!hasOpenProject() || currentProjectType() != QStringLiteral("series")) {
        setError(QStringLiteral("只有多集短剧作品可以移除剧集。"));
        return false;
    }
    if (m_draft.episodes.size() <= 1) {
        setError(QStringLiteral("多集短剧至少需要保留一集。"));
        return false;
    }
    const auto found = std::find_if(m_draft.episodes.begin(), m_draft.episodes.end(),
                                    [&episodeId](const EpisodeDraft& episode) {
                                        return episode.id == episodeId;
                                    });
    if (found == m_draft.episodes.end()) {
        setError(QStringLiteral("所选剧集不存在。"));
        return false;
    }
    const bool removedSelectedEpisode = m_selectedEpisodeId == episodeId;
    m_draft.voiceProfiles.removeIf([&](const auto& profile) { return profile.episodeId == episodeId; });
    m_draft.dialogueLines.removeIf([&](const auto& line) { return line.episodeId == episodeId; });
    m_draft.soundCues.removeIf([&](const auto& cue) { return cue.episodeId == episodeId; });
    m_draft.subtitleTracks.removeIf([&](const auto& track) { return track.episodeId == episodeId; });
    m_draft.editSequences.removeIf([&](const auto& sequence) { return sequence.episodeId == episodeId; });
    m_draft.episodes.erase(found);
    std::sort(m_draft.episodes.begin(), m_draft.episodes.end(),
              [](const EpisodeDraft& left, const EpisodeDraft& right) {
                  return left.sortOrder < right.sortOrder;
              });
    for (qsizetype index = 0; index < m_draft.episodes.size(); ++index) {
        m_draft.episodes[index].sortOrder = index;
    }
    if (removedSelectedEpisode) {
        m_selectedEpisodeId = m_draft.episodes.first().id;
    }
    invalidateConfirmation();
    clearError();
    markDraftChanged();
    emit episodeChanged();
    return true;
}

bool ProjectController::moveEpisode(const QString& episodeId, int direction)
{
    if ((direction != -1 && direction != 1) || currentProjectType() != QStringLiteral("series")) {
        setError(QStringLiteral("剧集移动方向无效。"));
        return false;
    }
    std::sort(m_draft.episodes.begin(), m_draft.episodes.end(),
              [](const EpisodeDraft& left, const EpisodeDraft& right) {
                  return left.sortOrder < right.sortOrder;
              });
    const auto found = std::find_if(m_draft.episodes.begin(), m_draft.episodes.end(),
                                    [&episodeId](const EpisodeDraft& episode) {
                                        return episode.id == episodeId;
                                    });
    if (found == m_draft.episodes.end()) {
        setError(QStringLiteral("所选剧集不存在。"));
        return false;
    }
    const qsizetype index = std::distance(m_draft.episodes.begin(), found);
    const qsizetype target = index + direction;
    if (target < 0 || target >= m_draft.episodes.size()) {
        return true;
    }
    std::swap(m_draft.episodes[index], m_draft.episodes[target]);
    for (qsizetype item = 0; item < m_draft.episodes.size(); ++item) {
        m_draft.episodes[item].sortOrder = item;
    }
    invalidateConfirmation();
    clearError();
    markDraftChanged();
    emit episodeChanged();
    return true;
}

bool ProjectController::createScene()
{
    EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        setError(QStringLiteral("请先打开作品并选择剧集。"));
        return false;
    }
    SceneDraft scene;
    scene.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    scene.sortOrder = episode->scenes.size();
    scene.title = QStringLiteral("新建场次");
    episode->scenes.append(scene);
    invalidateConfirmation(episode);
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::duplicateScene(const QString& sceneId)
{
    EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        setError(QStringLiteral("请先打开作品并选择剧集。"));
        return false;
    }
    auto found = std::find_if(episode->scenes.begin(), episode->scenes.end(),
                              [&sceneId](const SceneDraft& scene) {
                                  return scene.id == sceneId;
                              });
    if (found == episode->scenes.end()) {
        setError(QStringLiteral("所选场次不存在。"));
        return false;
    }

    SceneDraft copy = *found;
    copy.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    copy.title += QStringLiteral("（副本）");
    copy.contentStatus = QStringLiteral("draft");
    const qsizetype sceneIndex = std::distance(episode->scenes.begin(), found);
    episode->scenes.insert(sceneIndex + 1, copy);
    for (qsizetype index = 0; index < episode->scenes.size(); ++index) {
        episode->scenes[index].sortOrder = static_cast<int>(index);
    }

    QList<ScriptBlockDraft> copiedBlocks;
    QHash<QString, QString> copiedBlockIds;
    qsizetype insertionIndex = episode->scriptBlocks.size();
    for (qsizetype index = 0; index < episode->scriptBlocks.size(); ++index) {
        const ScriptBlockDraft& block = episode->scriptBlocks[index];
        if (block.sceneId != sceneId) {
            continue;
        }
        insertionIndex = index + 1;
        ScriptBlockDraft blockCopy = block;
        blockCopy.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        copiedBlockIds.insert(block.id, blockCopy.id);
        blockCopy.sceneId = copy.id;
        blockCopy.contentStatus = QStringLiteral("draft");
        copiedBlocks.append(blockCopy);
    }
    for (const ScriptBlockDraft& block : std::as_const(copiedBlocks)) {
        episode->scriptBlocks.insert(insertionIndex++, block);
    }
    QHash<QString, QString> copiedShotIds;
    QList<ShotDraft> copiedShots;
    for (const ShotDraft& shot : std::as_const(episode->shots)) {
        if (shot.sceneId != sceneId) {
            continue;
        }
        ShotDraft shotCopy = shot;
        shotCopy.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        regenerateShotDesignCandidateIds(&shotCopy);
        copiedShotIds.insert(shot.id, shotCopy.id);
        shotCopy.sceneId = copy.id;
        shotCopy.sortOrder = static_cast<int>(episode->shots.size() + copiedShots.size());
        shotCopy.title += QStringLiteral("（副本）");
        shotCopy.contentStatus = QStringLiteral("draft");
        shotCopy.workflowStatus = QStringLiteral("to_design");
        for (QString& blockId : shotCopy.scriptBlockIds) {
            if (copiedBlockIds.contains(blockId)) {
                blockId = copiedBlockIds.value(blockId);
            }
        }
        copiedShots.append(shotCopy);
    }
    const QList<VisualReferenceDraft> originalReferences = episode->visualReferences;
    for (VisualReferenceDraft reference : originalReferences) {
        if (reference.sceneId != sceneId) {
            continue;
        }
        reference.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        reference.sceneId = copy.id;
        reference.title += QStringLiteral("（副本）");
        QStringList remappedShotIds;
        for (const QString& shotId : std::as_const(reference.shotIds)) {
            if (copiedShotIds.contains(shotId)) {
                remappedShotIds.append(copiedShotIds.value(shotId));
            }
        }
        reference.shotIds = remappedShotIds;
        episode->visualReferences.append(reference);
    }
    episode->shots.append(copiedShots);
    normalizeScriptBlockOrder(&episode->scriptBlocks);
    episode->scriptText = composeScriptText(episode->scriptBlocks);
    invalidateConfirmation(episode);
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::removeScene(const QString& sceneId)
{
    EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        setError(QStringLiteral("请先打开作品并选择剧集。"));
        return false;
    }
    const auto found = std::find_if(episode->scenes.begin(), episode->scenes.end(),
                                    [&sceneId](const SceneDraft& scene) {
                                        return scene.id == sceneId;
                                    });
    if (found == episode->scenes.end()) {
        setError(QStringLiteral("所选场次不存在。"));
        return false;
    }
    for (ScriptBlockDraft& block : episode->scriptBlocks) {
        if (block.sceneId == sceneId) {
            block.sceneId.clear();
            block.contentStatus = QStringLiteral("draft");
        }
    }
    QStringList removedShotIds;
    for (const ShotDraft& shot : std::as_const(episode->shots)) {
        if (shot.sceneId == sceneId) {
            removedShotIds.append(shot.id);
        }
    }
    episode->shots.erase(std::remove_if(episode->shots.begin(), episode->shots.end(),
        [&sceneId](const ShotDraft& shot) { return shot.sceneId == sceneId; }),
        episode->shots.end());
    episode->visualReferences.erase(std::remove_if(episode->visualReferences.begin(),
        episode->visualReferences.end(), [&sceneId](const VisualReferenceDraft& reference) {
            return reference.sceneId == sceneId;
        }), episode->visualReferences.end());
    for (VisualReferenceDraft& reference : episode->visualReferences) {
        for (const QString& shotId : std::as_const(removedShotIds)) {
            reference.shotIds.removeAll(shotId);
        }
    }
    for (qsizetype index = 0; index < episode->shots.size(); ++index) {
        episode->shots[index].sortOrder = static_cast<int>(index);
    }
    episode->scenes.erase(found);
    std::sort(episode->scenes.begin(), episode->scenes.end(),
              [](const SceneDraft& left, const SceneDraft& right) {
                  return left.sortOrder < right.sortOrder;
              });
    for (qsizetype index = 0; index < episode->scenes.size(); ++index) {
        episode->scenes[index].sortOrder = index;
    }
    invalidateConfirmation(episode);
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::updateSceneTitle(const QString& sceneId, const QString& title)
{
    EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        setError(QStringLiteral("请先打开作品并选择剧集。"));
        return false;
    }
    const auto found = std::find_if(episode->scenes.begin(), episode->scenes.end(),
                                    [&sceneId](const SceneDraft& scene) {
                                        return scene.id == sceneId;
                                    });
    if (found == episode->scenes.end()) {
        setError(QStringLiteral("所选场次不存在。"));
        return false;
    }
    const QString normalized = title.isNull() ? QStringLiteral("") : title;
    if (found->title == normalized) {
        return true;
    }
    found->title = normalized;
    found->contentStatus = QStringLiteral("draft");
    invalidateConfirmation(episode);
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::updateSceneQualityFields(const QString& sceneId,
                                                 const QString& goal,
                                                 const QString& conflictOrTurn,
                                                 const QString& targetDurationSeconds)
{
    EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        setError(QStringLiteral("请先打开作品并选择剧集。"));
        return false;
    }
    auto found = std::find_if(episode->scenes.begin(), episode->scenes.end(),
                              [&sceneId](const SceneDraft& scene) {
                                  return scene.id == sceneId;
                              });
    if (found == episode->scenes.end()) {
        setError(QStringLiteral("所选场次不存在。"));
        return false;
    }

    QString normalizedGoal = goal.trimmed();
    QString normalizedConflict = conflictOrTurn.trimmed();
    if (normalizedGoal.isNull()) {
        normalizedGoal = QStringLiteral("");
    }
    if (normalizedConflict.isNull()) {
        normalizedConflict = QStringLiteral("");
    }
    const QString normalizedDuration = targetDurationSeconds.trimmed();
    int duration = 0;
    if (!normalizedDuration.isEmpty()) {
        bool validNumber = false;
        duration = normalizedDuration.toInt(&validNumber);
        if (!validNumber || duration < 1 || duration > 86400) {
            setError(QStringLiteral("场次目标时长请输入 1 到 86400 的秒数，或留空。"));
            return false;
        }
    }
    if (found->goal == normalizedGoal && found->conflictOrTurn == normalizedConflict
        && found->targetDurationSeconds == duration) {
        return true;
    }
    found->goal = normalizedGoal;
    found->conflictOrTurn = normalizedConflict;
    found->targetDurationSeconds = duration;
    found->contentStatus = QStringLiteral("draft");
    invalidateConfirmation(episode);
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::moveScene(const QString& sceneId, int direction)
{
    if (direction != -1 && direction != 1) {
        setError(QStringLiteral("场次移动方向无效。"));
        return false;
    }
    EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        setError(QStringLiteral("请先打开作品并选择剧集。"));
        return false;
    }
    const auto found = std::find_if(episode->scenes.begin(), episode->scenes.end(),
                                    [&sceneId](const SceneDraft& scene) {
                                        return scene.id == sceneId;
                                    });
    if (found == episode->scenes.end()) {
        setError(QStringLiteral("所选场次不存在。"));
        return false;
    }
    const qsizetype index = std::distance(episode->scenes.begin(), found);
    const qsizetype target = index + direction;
    if (target < 0 || target >= episode->scenes.size()) {
        return true;
    }
    std::swap(episode->scenes[index], episode->scenes[target]);
    for (qsizetype item = 0; item < episode->scenes.size(); ++item) {
        episode->scenes[item].sortOrder = item;
    }
    invalidateConfirmation(episode);
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::setSceneContentStatus(const QString& sceneId, const QString& status)
{
    if (status != QStringLiteral("draft") && status != QStringLiteral("confirmed")
        && status != QStringLiteral("suggestion")) {
        setError(QStringLiteral("场次内容状态无效。"));
        return false;
    }
    EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        setError(QStringLiteral("请先打开作品并选择剧集。"));
        return false;
    }
    auto found = std::find_if(
        episode->scenes.begin(), episode->scenes.end(),
        [&sceneId](const SceneDraft& scene) { return scene.id == sceneId; });
    if (found == episode->scenes.end()) {
        setError(QStringLiteral("所选场次不存在。"));
        return false;
    }
    if (found->contentStatus == status) {
        return true;
    }
    found->contentStatus = status;
    invalidateConfirmation(episode);
    clearError();
    markDraftChanged();
    return true;
}

QVariantList ProjectController::sceneHistory(const QString& sceneId)
{
    const EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr
        || std::none_of(episode->scenes.cbegin(), episode->scenes.cend(),
                        [&sceneId](const SceneDraft& scene) { return scene.id == sceneId; })) {
        setError(QStringLiteral("所选场次不存在。"));
        return {};
    }
    QString error;
    QVariantList history = m_repository.loadHistory(QStringLiteral("scene"), sceneId, &error);
    if (!error.isEmpty()) {
        setError(error);
    }
    return history;
}

bool ProjectController::createShot(const QString& sceneId)
{
    EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr
        || std::none_of(episode->scenes.cbegin(), episode->scenes.cend(),
                        [&sceneId](const SceneDraft& scene) { return scene.id == sceneId; })) {
        setError(QStringLiteral("请先选择一个有效场次，再添加镜头。"));
        return false;
    }
    ShotDraft shot;
    shot.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    shot.sceneId = sceneId;
    shot.sortOrder = static_cast<int>(episode->shots.size());
    shot.title = QStringLiteral("镜头 %1").arg(shot.sortOrder + 1);
    episode->shots.append(shot);
    invalidateConfirmation(episode);
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::updateShot(const QString& shotId,
                                   const QString& title,
                                   const QString& description)
{
    EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        setError(QStringLiteral("请先打开作品并选择剧集。"));
        return false;
    }
    auto shot = std::find_if(episode->shots.begin(), episode->shots.end(),
        [&shotId](const ShotDraft& item) { return item.id == shotId; });
    const QString normalizedTitle = title.trimmed();
    if (shot == episode->shots.end() || normalizedTitle.isEmpty()) {
        setError(QStringLiteral("镜头不存在或标题为空。"));
        return false;
    }
    const QString normalizedDescription = description.isNull() ? QStringLiteral("") : description;
    if (shot->title == normalizedTitle && shot->description == normalizedDescription) {
        return true;
    }
    shot->title = normalizedTitle;
    if (shot->description != normalizedDescription) {
        for (auto& candidate : shot->designCandidates)
            if (candidate.status == QStringLiteral("accepted"))
                candidate.status = QStringLiteral("candidate");
    }
    shot->description = normalizedDescription;
    shot->contentStatus = QStringLiteral("draft");
    invalidateConfirmation(episode);
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::setShotScriptBlock(const QString& shotId,
                                           const QString& blockId,
                                           bool linked)
{
    EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        setError(QStringLiteral("请先打开作品并选择剧集。"));
        return false;
    }
    auto shot = std::find_if(episode->shots.begin(), episode->shots.end(),
        [&shotId](const ShotDraft& item) { return item.id == shotId; });
    const bool blockExists = std::any_of(episode->scriptBlocks.cbegin(),
        episode->scriptBlocks.cend(), [&blockId](const ScriptBlockDraft& block) {
            return block.id == blockId;
        });
    if (shot == episode->shots.end() || !blockExists) {
        setError(QStringLiteral("镜头或剧本段落不存在。"));
        return false;
    }
    const bool current = shot->scriptBlockIds.contains(blockId);
    if (current == linked) {
        return true;
    }
    if (linked) {
        shot->scriptBlockIds.append(blockId);
    } else {
        shot->scriptBlockIds.removeAll(blockId);
    }
    shot->contentStatus = QStringLiteral("draft");
    invalidateConfirmation(episode);
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::setShotBibleReference(const QString& shotId,
                                              const QString& itemId,
                                              bool linked)
{
    EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        setError(QStringLiteral("请先打开作品并选择剧集。"));
        return false;
    }
    auto shot = std::find_if(episode->shots.begin(), episode->shots.end(),
        [&shotId](const ShotDraft& item) { return item.id == shotId; });
    const bool itemExists = std::any_of(m_draft.bibleItems.cbegin(), m_draft.bibleItems.cend(),
        [&itemId](const BibleItemDraft& item) { return item.id == itemId; });
    if (shot == episode->shots.end() || !itemExists) {
        setError(QStringLiteral("镜头或创作圣经条目不存在。"));
        return false;
    }
    const bool current = shot->bibleItemIds.contains(itemId);
    if (current == linked) {
        return true;
    }
    if (linked) {
        shot->bibleItemIds.append(itemId);
    } else {
        shot->bibleItemIds.removeAll(itemId);
    }
    shot->contentStatus = QStringLiteral("draft");
    invalidateConfirmation(episode);
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::setShotContentStatus(const QString& shotId, const QString& status)
{
    if (status != QStringLiteral("draft") && status != QStringLiteral("confirmed")
        && status != QStringLiteral("suggestion")) {
        setError(QStringLiteral("镜头状态无效。"));
        return false;
    }
    EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        setError(QStringLiteral("请先打开作品并选择剧集。"));
        return false;
    }
    auto shot = std::find_if(episode->shots.begin(), episode->shots.end(),
        [&shotId](const ShotDraft& item) { return item.id == shotId; });
    if (shot == episode->shots.end()) {
        setError(QStringLiteral("所选镜头不存在。"));
        return false;
    }
    if (shot->contentStatus == status) {
        return true;
    }
    shot->contentStatus = status;
    invalidateConfirmation(episode);
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::removeShot(const QString& shotId)
{
    EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        setError(QStringLiteral("请先打开作品并选择剧集。"));
        return false;
    }
    auto shot = std::find_if(episode->shots.begin(), episode->shots.end(),
        [&shotId](const ShotDraft& item) { return item.id == shotId; });
    if (shot == episode->shots.end()) {
        setError(QStringLiteral("所选镜头不存在。"));
        return false;
    }
    episode->shots.erase(shot);
    for (VisualReferenceDraft& reference : episode->visualReferences) {
        reference.shotIds.removeAll(shotId);
    }
    for (qsizetype index = 0; index < episode->shots.size(); ++index) {
        episode->shots[index].sortOrder = static_cast<int>(index);
    }
    invalidateConfirmation(episode);
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::createVisualReference(const QString& sceneId)
{
    EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr
        || std::none_of(episode->scenes.cbegin(), episode->scenes.cend(),
                        [&sceneId](const SceneDraft& scene) { return scene.id == sceneId; })) {
        setError(QStringLiteral("请先选择一个有效场次，再添加视觉参考。"));
        return false;
    }
    VisualReferenceDraft reference;
    reference.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    reference.sceneId = sceneId;
    reference.title = QStringLiteral("视觉参考 %1")
                          .arg(episode->visualReferences.size() + 1);
    episode->visualReferences.append(reference);
    invalidateConfirmation(episode);
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::updateVisualReference(const QString& referenceId,
                                              const QString& title,
                                              const QString& description,
                                              const QString& usage)
{
    EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        setError(QStringLiteral("请先打开作品并选择剧集。"));
        return false;
    }
    auto reference = std::find_if(episode->visualReferences.begin(),
        episode->visualReferences.end(), [&referenceId](const VisualReferenceDraft& item) {
            return item.id == referenceId;
        });
    const QStringList usages{
        QStringLiteral("character_appearance"), QStringLiteral("location"),
        QStringLiteral("composition"), QStringLiteral("costume"),
        QStringLiteral("prop"), QStringLiteral("emotion"),
        QStringLiteral("lighting"), QStringLiteral("color"), QStringLiteral("style")};
    const QString normalizedTitle = title.trimmed();
    if (reference == episode->visualReferences.end() || normalizedTitle.isEmpty()
        || !usages.contains(usage)) {
        setError(QStringLiteral("视觉参考不存在，或标题/用途无效。"));
        return false;
    }
    const QString normalizedDescription = description.isNull() ? QStringLiteral("") : description;
    if (reference->title == normalizedTitle && reference->description == normalizedDescription
        && reference->usage == usage) {
        return true;
    }
    reference->title = normalizedTitle;
    reference->description = normalizedDescription;
    reference->usage = usage;
    invalidateConfirmation(episode);
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::setVisualReferenceShot(const QString& referenceId,
                                                const QString& shotId,
                                                bool linked)
{
    EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        setError(QStringLiteral("请先打开作品并选择剧集。"));
        return false;
    }
    auto reference = std::find_if(episode->visualReferences.begin(),
        episode->visualReferences.end(), [&referenceId](const VisualReferenceDraft& item) {
            return item.id == referenceId;
        });
    const bool shotExists = std::any_of(episode->shots.cbegin(), episode->shots.cend(),
        [&shotId](const ShotDraft& shot) { return shot.id == shotId; });
    if (reference == episode->visualReferences.end() || !shotExists) {
        setError(QStringLiteral("视觉参考或镜头不存在。"));
        return false;
    }
    const bool current = reference->shotIds.contains(shotId);
    if (current == linked) {
        return true;
    }
    if (linked) {
        reference->shotIds.append(shotId);
    } else {
        reference->shotIds.removeAll(shotId);
    }
    invalidateConfirmation(episode);
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::splitVisualReferenceForShot(const QString& referenceId,
                                                    const QString& shotId)
{
    EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        setError(QStringLiteral("请先打开作品并选择剧集。"));
        return false;
    }
    auto reference = std::find_if(episode->visualReferences.begin(),
        episode->visualReferences.end(), [&referenceId](const VisualReferenceDraft& item) {
            return item.id == referenceId;
        });
    const auto shot = std::find_if(episode->shots.cbegin(), episode->shots.cend(),
        [&shotId](const ShotDraft& item) { return item.id == shotId; });
    if (reference == episode->visualReferences.end() || shot == episode->shots.cend()
        || !reference->shotIds.contains(shotId)) {
        setError(QStringLiteral("所选视觉参考未关联该镜头，无法拆分。"));
        return false;
    }

    VisualReferenceDraft independent = *reference;
    independent.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    independent.title = (reference->title + QStringLiteral("（镜头专用）")).left(120);
    independent.shotIds = {shotId};
    // 图片内容不可变，两个独立参考可共享原图文件；之后候选和采用状态分别保存。
    reference->shotIds.removeAll(shotId);
    episode->visualReferences.append(independent);
    invalidateConfirmation(episode);
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::setVisualReferenceBibleItem(const QString& referenceId,
                                                    const QString& itemId,
                                                    bool linked)
{
    EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        setError(QStringLiteral("请先打开作品并选择剧集。"));
        return false;
    }
    auto reference = std::find_if(episode->visualReferences.begin(),
        episode->visualReferences.end(), [&referenceId](const VisualReferenceDraft& item) {
            return item.id == referenceId;
        });
    const bool itemExists = std::any_of(m_draft.bibleItems.cbegin(), m_draft.bibleItems.cend(),
        [&itemId](const BibleItemDraft& item) { return item.id == itemId; });
    if (reference == episode->visualReferences.end() || !itemExists) {
        setError(QStringLiteral("视觉参考或创作圣经条目不存在。"));
        return false;
    }
    const bool current = reference->bibleItemIds.contains(itemId);
    if (current == linked) {
        return true;
    }
    if (linked) {
        reference->bibleItemIds.append(itemId);
    } else {
        reference->bibleItemIds.removeAll(itemId);
    }
    invalidateConfirmation(episode);
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::removeVisualReference(const QString& referenceId)
{
    EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        setError(QStringLiteral("请先打开作品并选择剧集。"));
        return false;
    }
    auto reference = std::find_if(episode->visualReferences.begin(),
        episode->visualReferences.end(), [&referenceId](const VisualReferenceDraft& item) {
            return item.id == referenceId;
        });
    if (reference == episode->visualReferences.end()) {
        setError(QStringLiteral("所选视觉参考不存在。"));
        return false;
    }
    episode->visualReferences.erase(reference);
    invalidateConfirmation(episode);
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::createScriptBlock(const QString& blockType, const QString& sceneId)
{
    EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        setError(QStringLiteral("请先打开作品并选择剧集。"));
        return false;
    }
    if (!scriptcatalog::isBlockType(blockType)) {
        setError(QStringLiteral("剧本段落类型无效。"));
        return false;
    }
    if (!sceneId.isEmpty()
        && std::none_of(episode->scenes.cbegin(), episode->scenes.cend(),
                        [&sceneId](const SceneDraft& scene) { return scene.id == sceneId; })) {
        setError(QStringLiteral("所选场次不属于当前剧集。"));
        return false;
    }
    ScriptBlockDraft block;
    block.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    block.sceneId = sceneId;
    block.blockType = blockType;
    block.text = QStringLiteral("");
    block.sortOrder = episode->scriptBlocks.size();
    episode->scriptBlocks.append(block);
    episode->scriptText = composeScriptText(episode->scriptBlocks);
    invalidateConfirmation(episode);
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::updateScriptBlock(const QString& blockId,
                                          const QString& blockType,
                                          const QString& text)
{
    EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        setError(QStringLiteral("请先打开作品并选择剧集。"));
        return false;
    }
    if (!scriptcatalog::isBlockType(blockType)) {
        setError(QStringLiteral("剧本段落类型无效。"));
        return false;
    }
    auto found = std::find_if(
        episode->scriptBlocks.begin(), episode->scriptBlocks.end(),
        [&blockId](const ScriptBlockDraft& block) { return block.id == blockId; });
    if (found == episode->scriptBlocks.end()) {
        setError(QStringLiteral("所选剧本段落不存在。"));
        return false;
    }
    const QString normalizedText = text.isNull() ? QStringLiteral("") : text;
    if (found->blockType == blockType && found->text == normalizedText) {
        return true;
    }
    found->blockType = blockType;
    found->text = normalizedText;
    found->contentStatus = QStringLiteral("draft");
    episode->scriptText = composeScriptText(episode->scriptBlocks);
    invalidateConfirmation(episode);
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::setScriptBlockScene(const QString& blockId, const QString& sceneId)
{
    EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        setError(QStringLiteral("请先打开作品并选择剧集。"));
        return false;
    }
    if (!sceneId.isEmpty()
        && std::none_of(episode->scenes.cbegin(), episode->scenes.cend(),
                        [&sceneId](const SceneDraft& scene) { return scene.id == sceneId; })) {
        setError(QStringLiteral("所选场次不属于当前剧集。"));
        return false;
    }
    auto found = std::find_if(
        episode->scriptBlocks.begin(), episode->scriptBlocks.end(),
        [&blockId](const ScriptBlockDraft& block) { return block.id == blockId; });
    if (found == episode->scriptBlocks.end()) {
        setError(QStringLiteral("所选剧本段落不存在。"));
        return false;
    }
    if (found->sceneId == sceneId) {
        return true;
    }
    found->sceneId = sceneId;
    found->contentStatus = QStringLiteral("draft");
    invalidateConfirmation(episode);
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::setScriptBlockStatus(const QString& blockId, const QString& status)
{
    if (status != QStringLiteral("draft") && status != QStringLiteral("confirmed")
        && status != QStringLiteral("suggestion")) {
        setError(QStringLiteral("剧本段落内容状态无效。"));
        return false;
    }
    EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        setError(QStringLiteral("请先打开作品并选择剧集。"));
        return false;
    }
    auto found = std::find_if(
        episode->scriptBlocks.begin(), episode->scriptBlocks.end(),
        [&blockId](const ScriptBlockDraft& block) { return block.id == blockId; });
    if (found == episode->scriptBlocks.end()) {
        setError(QStringLiteral("所选剧本段落不存在。"));
        return false;
    }
    if (found->contentStatus == status) {
        return true;
    }
    found->contentStatus = status;
    invalidateConfirmation(episode);
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::removeScriptBlock(const QString& blockId)
{
    EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        setError(QStringLiteral("请先打开作品并选择剧集。"));
        return false;
    }
    const auto found = std::find_if(
        episode->scriptBlocks.begin(), episode->scriptBlocks.end(),
        [&blockId](const ScriptBlockDraft& block) { return block.id == blockId; });
    if (found == episode->scriptBlocks.end()) {
        setError(QStringLiteral("所选剧本段落不存在。"));
        return false;
    }
    episode->scriptBlocks.erase(found);
    for (ShotDraft& shot : episode->shots) {
        shot.scriptBlockIds.removeAll(blockId);
    }
    normalizeScriptBlockOrder(&episode->scriptBlocks);
    episode->scriptText = composeScriptText(episode->scriptBlocks);
    invalidateConfirmation(episode);
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::moveScriptBlock(const QString& blockId, int direction)
{
    if (direction != -1 && direction != 1) {
        setError(QStringLiteral("剧本段落移动方向无效。"));
        return false;
    }
    EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        setError(QStringLiteral("请先打开作品并选择剧集。"));
        return false;
    }
    normalizeScriptBlockOrder(&episode->scriptBlocks);
    const auto found = std::find_if(
        episode->scriptBlocks.begin(), episode->scriptBlocks.end(),
        [&blockId](const ScriptBlockDraft& block) { return block.id == blockId; });
    if (found == episode->scriptBlocks.end()) {
        setError(QStringLiteral("所选剧本段落不存在。"));
        return false;
    }
    const qsizetype index = std::distance(episode->scriptBlocks.begin(), found);
    const qsizetype target = index + direction;
    if (target < 0 || target >= episode->scriptBlocks.size()) {
        return true;
    }
    std::swap(episode->scriptBlocks[index], episode->scriptBlocks[target]);
    episode->scriptBlocks[index].sortOrder = static_cast<int>(index);
    episode->scriptBlocks[target].sortOrder = static_cast<int>(target);
    normalizeScriptBlockOrder(&episode->scriptBlocks);
    episode->scriptText = composeScriptText(episode->scriptBlocks);
    invalidateConfirmation(episode);
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::duplicateScriptBlock(const QString& blockId)
{
    EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        setError(QStringLiteral("请先打开作品并选择剧集。"));
        return false;
    }
    normalizeScriptBlockOrder(&episode->scriptBlocks);
    const auto found = std::find_if(
        episode->scriptBlocks.cbegin(), episode->scriptBlocks.cend(),
        [&blockId](const ScriptBlockDraft& block) { return block.id == blockId; });
    if (found == episode->scriptBlocks.cend()) {
        setError(QStringLiteral("所选剧本段落不存在。"));
        return false;
    }
    ScriptBlockDraft copy = *found;
    copy.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    copy.contentStatus = QStringLiteral("draft");
    copy.sortOrder += 1;
    episode->scriptBlocks.insert(copy.sortOrder, copy);
    normalizeScriptBlockOrder(&episode->scriptBlocks);
    episode->scriptText = composeScriptText(episode->scriptBlocks);
    invalidateConfirmation(episode);
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::splitScriptBlock(const QString& blockId, int cursorPosition)
{
    EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        setError(QStringLiteral("请先打开作品并选择剧集。"));
        return false;
    }
    auto found = std::find_if(
        episode->scriptBlocks.begin(), episode->scriptBlocks.end(),
        [&blockId](const ScriptBlockDraft& block) { return block.id == blockId; });
    if (found == episode->scriptBlocks.end()) {
        setError(QStringLiteral("所选剧本段落不存在。"));
        return false;
    }
    if (cursorPosition <= 0 || cursorPosition >= found->text.size()) {
        setError(QStringLiteral("请将光标放在段落文字中间再拆分。"));
        return false;
    }
    if (found->text.at(cursorPosition - 1).isHighSurrogate()
        && found->text.at(cursorPosition).isLowSurrogate()) {
        setError(QStringLiteral("不能在一个完整字符内部拆分，请调整光标位置。"));
        return false;
    }
    ScriptBlockDraft second = *found;
    second.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    found->contentStatus = QStringLiteral("draft");
    second.contentStatus = QStringLiteral("draft");
    second.sortOrder = found->sortOrder + 1;
    second.text = found->text.mid(cursorPosition);
    found->text = found->text.left(cursorPosition);
    episode->scriptBlocks.insert(second.sortOrder, second);
    // 一个已被镜头引用的段落拆分后，两部分都继续作为该镜头的依据。
    for (auto& shot : episode->shots) {
        const auto index = shot.scriptBlockIds.indexOf(blockId);
        if (index >= 0) {
            shot.scriptBlockIds.insert(index + 1, second.id);
            shot.contentStatus = QStringLiteral("draft");
        }
    }
    normalizeScriptBlockOrder(&episode->scriptBlocks);
    episode->scriptText = composeScriptText(episode->scriptBlocks);
    invalidateConfirmation(episode);
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::mergeScriptBlocks(const QString& firstBlockId,
                                          const QString& secondBlockId)
{
    EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        setError(QStringLiteral("请先打开作品并选择剧集。"));
        return false;
    }
    normalizeScriptBlockOrder(&episode->scriptBlocks);
    auto first = std::find_if(
        episode->scriptBlocks.begin(), episode->scriptBlocks.end(),
        [&firstBlockId](const ScriptBlockDraft& block) { return block.id == firstBlockId; });
    const auto second = std::find_if(
        episode->scriptBlocks.begin(), episode->scriptBlocks.end(),
        [&secondBlockId](const ScriptBlockDraft& block) { return block.id == secondBlockId; });
    if (first == episode->scriptBlocks.end() || second == episode->scriptBlocks.end()
        || second != first + 1 || first->sceneId != second->sceneId
        || first->blockType != second->blockType
        || first->contentStatus != second->contentStatus) {
        setError(QStringLiteral("只能合并同一场次中相邻、类型和状态相同的剧本段落。"));
        return false;
    }
    first->text += second->text;
    first->contentStatus = QStringLiteral("draft");
    episode->scriptBlocks.erase(second);
    // 迁移被合并段落的稳定引用，避免保存失败或镜头丢失来源。
    for (auto& shot : episode->shots) {
        if (!shot.scriptBlockIds.contains(secondBlockId)) continue;
        for (auto& id : shot.scriptBlockIds) if (id == secondBlockId) id = firstBlockId;
        shot.scriptBlockIds.removeDuplicates();
        shot.contentStatus = QStringLiteral("draft");
    }
    normalizeScriptBlockOrder(&episode->scriptBlocks);
    episode->scriptText = composeScriptText(episode->scriptBlocks);
    invalidateConfirmation(episode);
    clearError();
    markDraftChanged();
    return true;
}

QVariantList ProjectController::scriptBlockHistory(const QString& blockId)
{
    const EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr
        || std::none_of(episode->scriptBlocks.cbegin(), episode->scriptBlocks.cend(),
                        [&blockId](const ScriptBlockDraft& block) { return block.id == blockId; })) {
        setError(QStringLiteral("所选剧本段落不存在。"));
        return {};
    }
    QString error;
    QVariantList history = m_repository.loadHistory(QStringLiteral("script_block"),
                                                    blockId, &error);
    if (!error.isEmpty()) {
        setError(error);
    }
    return history;
}

bool ProjectController::createScriptVersion(const QString& language,
                                            const QString& versionType,
                                            const QString& sourceVersionId)
{
    EpisodeDraft* episode = selectedEpisode();
    const QString normalizedLanguage = language.trimmed();
    if (episode == nullptr || normalizedLanguage.isEmpty()
        || !scriptcatalog::isVersionType(versionType)) {
        setError(QStringLiteral("请填写剧本版本语言并选择有效的版本类型。"));
        return false;
    }
    const ScriptVersionDraft* source = nullptr;
    QString resolvedSourceVersionId = sourceVersionId;
    if (resolvedSourceVersionId.isEmpty()
        && versionType != QStringLiteral("original")) {
        ScriptVersionDraft original;
        original.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        original.language = episode->brief.language;
        original.versionType = QStringLiteral("original");
        original.contentStatus = episode->contentStatus == QStringLiteral("confirmed")
                                     ? QStringLiteral("confirmed")
                                     : QStringLiteral("draft");
        for (const ScriptBlockDraft& sourceBlock : episode->scriptBlocks) {
            ScriptBlockDraft block = sourceBlock;
            block.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            original.blocks.append(block);
        }
        if (original.blocks.isEmpty()) {
            ScriptBlockDraft block;
            block.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            original.blocks.append(block);
        }
        resolvedSourceVersionId = original.id;
        episode->scriptVersions.append(original);
    }
    if (!resolvedSourceVersionId.isEmpty()) {
        const auto found = std::find_if(
            episode->scriptVersions.cbegin(), episode->scriptVersions.cend(),
            [&resolvedSourceVersionId](const ScriptVersionDraft& version) {
                return version.id == resolvedSourceVersionId;
            });
        if (found == episode->scriptVersions.cend()) {
            setError(QStringLiteral("所选剧本版本来源不存在。"));
            return false;
        }
        source = &*found;
    }

    ScriptVersionDraft version;
    version.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    version.language = normalizedLanguage;
    version.versionType = versionType;
    version.sourceVersionId = resolvedSourceVersionId;
    version.contentStatus = versionType == QStringLiteral("generated_candidate")
                                ? QStringLiteral("candidate")
                            : versionType == QStringLiteral("confirmed")
                                ? QStringLiteral("confirmed")
                            : versionType == QStringLiteral("archived")
                                ? QStringLiteral("archived")
                                : QStringLiteral("draft");
    const QList<ScriptBlockDraft>& sourceBlocks = source == nullptr
                                                       ? episode->scriptBlocks
                                                       : source->blocks;
    for (const ScriptBlockDraft& sourceBlock : sourceBlocks) {
        ScriptBlockDraft block = sourceBlock;
        block.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        block.contentStatus = QStringLiteral("draft");
        version.blocks.append(block);
    }
    if (version.blocks.isEmpty()) {
        ScriptBlockDraft block;
        block.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        version.blocks.append(block);
    }
    episode->scriptVersions.append(version);
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::updateScriptVersionBlock(const QString& versionId,
                                                 const QString& blockId,
                                                 const QString& text)
{
    EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        setError(QStringLiteral("请先打开作品并选择剧集。"));
        return false;
    }
    auto version = std::find_if(
        episode->scriptVersions.begin(), episode->scriptVersions.end(),
        [&versionId](const ScriptVersionDraft& item) { return item.id == versionId; });
    if (version == episode->scriptVersions.end()) {
        setError(QStringLiteral("所选剧本版本不存在。"));
        return false;
    }
    if (version->contentStatus == QStringLiteral("archived")
        || version->contentStatus == QStringLiteral("confirmed")) {
        setError(QStringLiteral("已确认或归档版本为只读状态，请先复制为新版本再编辑。"));
        return false;
    }
    auto block = std::find_if(
        version->blocks.begin(), version->blocks.end(),
        [&blockId](const ScriptBlockDraft& item) { return item.id == blockId; });
    if (block == version->blocks.end()) {
        setError(QStringLiteral("所选剧本版本段落不存在。"));
        return false;
    }
    const QString normalizedText = text.isNull() ? QStringLiteral("") : text;
    if (block->text == normalizedText) {
        return true;
    }
    block->text = normalizedText;
    block->contentStatus = QStringLiteral("draft");
    if (version->contentStatus == QStringLiteral("confirmed")) {
        version->contentStatus = QStringLiteral("draft");
    }
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::setScriptVersionStatus(const QString& versionId, const QString& status)
{
    if (!scriptcatalog::isVersionStatus(status)) {
        setError(QStringLiteral("剧本版本状态无效。"));
        return false;
    }
    EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        setError(QStringLiteral("请先打开作品并选择剧集。"));
        return false;
    }
    auto version = std::find_if(
        episode->scriptVersions.begin(), episode->scriptVersions.end(),
        [&versionId](const ScriptVersionDraft& item) { return item.id == versionId; });
    if (version == episode->scriptVersions.end()) {
        setError(QStringLiteral("所选剧本版本不存在。"));
        return false;
    }
    if (version->contentStatus == status) {
        return true;
    }
    version->contentStatus = status;
    clearError();
    markDraftChanged();
    return true;
}

QString ProjectController::compareScriptVersions(const QString& firstVersionId,
                                                 const QString& secondVersionId)
{
    const EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        setError(QStringLiteral("请先打开作品并选择剧集。"));
        return {};
    }
    const auto findText = [&episode](const QString& versionId,
                                     QString* text) -> bool {
        if (versionId.isEmpty()) {
            *text = episode->scriptText;
            return true;
        }
        const auto found = std::find_if(
            episode->scriptVersions.cbegin(), episode->scriptVersions.cend(),
            [&versionId](const ScriptVersionDraft& version) {
                return version.id == versionId;
            });
        if (found == episode->scriptVersions.cend()) {
            return false;
        }
        *text = scriptVersionText(found->blocks);
        return true;
    };
    QString before;
    QString after;
    if (!findText(firstVersionId, &before) || !findText(secondVersionId, &after)) {
        setError(QStringLiteral("用于比较的剧本版本不存在。"));
        return {};
    }
    clearError();
    return createLineDiff(before, after);
}

bool ProjectController::restoreScriptVersion(const QString& versionId)
{
    EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        setError(QStringLiteral("请先打开作品并选择剧集。"));
        return false;
    }
    const auto version = std::find_if(
        episode->scriptVersions.cbegin(), episode->scriptVersions.cend(),
        [&versionId](const ScriptVersionDraft& item) { return item.id == versionId; });
    if (version == episode->scriptVersions.cend()) {
        setError(QStringLiteral("所选剧本版本不存在。"));
        return false;
    }
    const ScriptVersionDraft sourceVersion = *version;
    QSet<QString> sceneIds;
    for (const SceneDraft& scene : episode->scenes) {
        sceneIds.insert(scene.id);
    }
    for (const ScriptBlockDraft& block : sourceVersion.blocks) {
        if (!block.sceneId.isEmpty() && !sceneIds.contains(block.sceneId)) {
            setError(QStringLiteral("该版本引用了当前剧集中已不存在的场次，无法恢复。"));
            return false;
        }
    }

    ScriptVersionDraft backup;
    backup.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    backup.language = episode->brief.language;
    backup.versionType = QStringLiteral("user_edit");
    backup.contentStatus = QStringLiteral("confirmed");
    backup.sourceVersionId = versionId;
    for (const ScriptBlockDraft& current : episode->scriptBlocks) {
        ScriptBlockDraft block = current;
        block.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        backup.blocks.append(block);
    }
    episode->scriptVersions.append(backup);

    QList<ScriptBlockDraft> restoredBlocks;
    for (const ScriptBlockDraft& sourceBlock : sourceVersion.blocks) {
        ScriptBlockDraft block = sourceBlock;
        block.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        block.contentStatus = QStringLiteral("draft");
        restoredBlocks.append(block);
    }
    if (restoredBlocks.isEmpty()) {
        ScriptBlockDraft block;
        block.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        restoredBlocks.append(block);
    }
    episode->scriptBlocks = restoredBlocks;
    episode->scriptText = composeScriptText(episode->scriptBlocks);
    episode->brief.language = sourceVersion.language;
    invalidateConfirmation(episode);
    clearError();
    markDraftChanged();
    return true;
}

QVariantList ProjectController::scriptVersionHistory(const QString& versionId)
{
    const EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr
        || std::none_of(episode->scriptVersions.cbegin(), episode->scriptVersions.cend(),
                        [&versionId](const ScriptVersionDraft& version) {
                            return version.id == versionId;
                        })) {
        setError(QStringLiteral("所选剧本版本不存在。"));
        return {};
    }
    QString error;
    QVariantList history = m_repository.loadHistory(QStringLiteral("script_version"),
                                                    versionId, &error);
    if (!error.isEmpty()) {
        setError(error);
    }
    return history;
}

bool ProjectController::setStoryImpactIntentional(const QString& impactId,
                                                  bool intentional,
                                                  const QString& reason)
{
    if (intentional && !canReviewSceneImpact(impactId)) return false;
    QString error;
    if (!m_repository.setStoryImpactReview(impactId,
                                          intentional ? QStringLiteral("intentional")
                                                      : QStringLiteral("open"),
                                          reason,
                                          &error)) {
        setError(error);
        return false;
    }
    clearError();
    refreshStoryImpacts();
    return true;
}

bool ProjectController::setStoryImpactReviewed(const QString& impactId, bool reviewed)
{
    if (reviewed && !canReviewSceneImpact(impactId)) return false;
    QString error;
    if (!m_repository.setStoryImpactReview(impactId,
                                           reviewed ? QStringLiteral("reviewed")
                                                    : QStringLiteral("open"),
                                           QString(),
                                           &error)) {
        setError(error);
        return false;
    }
    clearError();
    refreshStoryImpacts();
    return true;
}

QVariantMap ProjectController::aiContextSnapshot(const QString& targetType,
                                                 const QString& targetId,
                                                 bool includeBrief,
                                                 bool includeBible,
                                                 bool includeScript) const
{
    const auto invalid = [](const QString& message) {
        return QVariantMap{{QStringLiteral("valid"), false},
                           {QStringLiteral("error"), message}};
    };
    if (!hasOpenProject()) {
        return invalid(QStringLiteral("请先打开作品。"));
    }

    const EpisodeDraft* targetEpisode = nullptr;
    const SceneDraft* targetScene = nullptr;
    const ScriptBlockDraft* targetBlock = nullptr;
    const BibleItemDraft* targetBibleItem = nullptr;
    const ShotDraft* targetShot = nullptr;
    if (targetType == QStringLiteral("project")) {
        if (!targetId.isEmpty() && targetId != currentProjectId()) {
            return invalid(QStringLiteral("所选作品目标已失效。"));
        }
    } else if (targetType == QStringLiteral("episode")) {
        const auto episode = std::find_if(m_draft.episodes.cbegin(), m_draft.episodes.cend(),
                                          [&targetId](const EpisodeDraft& item) {
                                              return item.id == targetId;
                                          });
        if (episode == m_draft.episodes.cend()) {
            return invalid(QStringLiteral("所选剧集目标已失效。"));
        }
        targetEpisode = &*episode;
    } else if (targetType == QStringLiteral("scene")) {
        for (const EpisodeDraft& episode : m_draft.episodes) {
            const auto scene = std::find_if(episode.scenes.cbegin(), episode.scenes.cend(),
                                            [&targetId](const SceneDraft& item) {
                                                return item.id == targetId;
                                            });
            if (scene != episode.scenes.cend()) {
                targetEpisode = &episode;
                targetScene = &*scene;
                break;
            }
        }
        if (targetScene == nullptr) {
            return invalid(QStringLiteral("所选场次目标已失效。"));
        }
    } else if (targetType == QStringLiteral("shot")) {
        for (const EpisodeDraft& episode : m_draft.episodes) {
            const auto shot = std::find_if(episode.shots.cbegin(), episode.shots.cend(),
                                           [&targetId](const ShotDraft& item) {
                                               return item.id == targetId;
                                           });
            if (shot != episode.shots.cend()) {
                targetEpisode = &episode;
                targetShot = &*shot;
                const auto scene = std::find_if(
                    episode.scenes.cbegin(), episode.scenes.cend(),
                    [&shot](const SceneDraft& item) { return item.id == shot->sceneId; });
                if (scene != episode.scenes.cend()) {
                    targetScene = &*scene;
                }
                break;
            }
        }
        if (targetShot == nullptr) {
            return invalid(QStringLiteral("所选镜头目标已失效。"));
        }
    } else if (targetType == QStringLiteral("script_block")) {
        for (const EpisodeDraft& episode : m_draft.episodes) {
            const auto block = std::find_if(episode.scriptBlocks.cbegin(),
                                            episode.scriptBlocks.cend(),
                                            [&targetId](const ScriptBlockDraft& item) {
                                                return item.id == targetId;
                                            });
            if (block != episode.scriptBlocks.cend()) {
                targetEpisode = &episode;
                targetBlock = &*block;
                break;
            }
        }
        if (targetBlock == nullptr) {
            return invalid(QStringLiteral("所选剧本段落目标已失效。"));
        }
    } else if (targetType == QStringLiteral("bible_item")) {
        const auto item = std::find_if(m_draft.bibleItems.cbegin(), m_draft.bibleItems.cend(),
                                       [&targetId](const BibleItemDraft& value) {
                                           return value.id == targetId;
                                       });
        if (item == m_draft.bibleItems.cend()) {
            return invalid(QStringLiteral("所选创作圣经条目已失效。"));
        }
        targetBibleItem = &*item;
    } else {
        return invalid(QStringLiteral("AI 任务目标类型无效。"));
    }

    QStringList contextParts;
    QVariantList sources;
    QJsonArray targetScriptBlocks;
    QSet<QString> targetBibleItemIds;
    if (targetEpisode != nullptr) {
        for (const QString& id : targetEpisode->bibleItemIds) targetBibleItemIds.insert(id);
    }
    if (targetScene != nullptr) {
        for (const QString& id : targetScene->bibleItemIds) targetBibleItemIds.insert(id);
    }
    if (targetShot != nullptr) {
        for (const QString& id : targetShot->bibleItemIds) targetBibleItemIds.insert(id);
    }
    const auto addSource = [&contextParts, &sources](const QString& sourceType,
                                                    const QString& sourceId,
                                                    const QString& title,
                                                    const QString& content) {
        if (content.trimmed().isEmpty()) {
            return;
        }
        contextParts.append(QStringLiteral("## ") + title + QStringLiteral("\n") + content);
        sources.append(QVariantMap{
            {QStringLiteral("type"), sourceType},
            {QStringLiteral("id"), sourceId},
            {QStringLiteral("title"), title},
            {QStringLiteral("characters"), content.size()}
        });
    };
    const auto briefText = [](const CreativeBrief& brief) {
        QStringList fields;
        const auto add = [&fields](const QString& label, const QString& value) {
            if (!value.trimmed().isEmpty()) {
                fields.append(label + QStringLiteral("：") + value.trimmed());
            }
        };
        add(QStringLiteral("故事想法"), brief.description);
        add(QStringLiteral("故事梗概"), brief.storySynopsis);
        add(QStringLiteral("题材"), brief.genre);
        add(QStringLiteral("主题"), brief.theme);
        add(QStringLiteral("核心冲突"), brief.centralConflict);
        add(QStringLiteral("人物关系"), brief.characterRelationships);
        add(QStringLiteral("结局方向"), brief.endingDirection);
        add(QStringLiteral("分集大纲"), brief.episodeOutline);
        add(QStringLiteral("场次大纲"), brief.sceneOutline);
        add(QStringLiteral("目标受众"), brief.targetAudience);
        add(QStringLiteral("情绪基调"), brief.tone);
        add(QStringLiteral("目标时长"), brief.targetDuration);
        add(QStringLiteral("创作语言"), brief.language);
        add(QStringLiteral("平台方向"), brief.platformDirection);
        add(QStringLiteral("必须包含"), brief.requiredElements);
        add(QStringLiteral("禁止元素"), brief.forbiddenElements);
        return fields.join(QLatin1Char('\n'));
    };

    if (includeBrief) {
        addSource(QStringLiteral("project_brief"), currentProjectId(),
                  QStringLiteral("作品创作简报：") + currentProjectName(),
                  briefText(m_draft.brief));
        if (targetEpisode != nullptr) {
            addSource(QStringLiteral("episode_brief"), targetEpisode->id,
                      QStringLiteral("剧集创作简报：") + targetEpisode->title,
                      briefText(targetEpisode->brief));
        }
    }

    if (includeBible) {
        for (const BibleItemDraft& item : m_draft.bibleItems) {
            if (targetBibleItem != nullptr && item.id != targetBibleItem->id) {
                continue;
            }
            if (targetEpisode != nullptr && !targetBibleItemIds.contains(item.id)) {
                continue;
            }
            QStringList details;
            for (auto detail = item.details.cbegin(); detail != item.details.cend(); ++detail) {
                if (!detail.value().toString().trimmed().isEmpty()) {
                    details.append(detail.key() + QStringLiteral("：")
                                   + detail.value().toString().trimmed());
                }
            }
            QString content = QStringLiteral("类型：") + item.itemType
                              + QStringLiteral("\n设定：") + item.name;
            if (!item.description.trimmed().isEmpty()) {
                content += QStringLiteral("\n说明：") + item.description.trimmed();
            }
            content += QStringLiteral("\n确定性：") + item.certaintyStatus;
            if (!details.isEmpty()) {
                content += QStringLiteral("\n") + details.join(QLatin1Char('\n'));
            }
            addSource(QStringLiteral("bible_item"), item.id,
                      QStringLiteral("创作圣经：") + item.name, content);
        }
    }

    if (includeScript) {
        const auto appendEpisodeScript = [&](const EpisodeDraft& episode,
                                             const QString& sceneId,
                                             const QString& blockId) {
            for (const ScriptBlockDraft& block : episode.scriptBlocks) {
                if (targetShot != nullptr && !targetShot->scriptBlockIds.contains(block.id)) {
                    continue;
                }
                if (!blockId.isEmpty() && block.id != blockId) {
                    continue;
                }
                if (blockId.isEmpty() && !sceneId.isEmpty() && block.sceneId != sceneId) {
                    continue;
                }
                if (block.text.trimmed().isEmpty()) {
                    continue;
                }
                QString title = episode.title + QStringLiteral(" · ") + block.blockType;
                QString sceneTitle;
                if (!block.sceneId.isEmpty()) {
                    const auto scene = std::find_if(episode.scenes.cbegin(), episode.scenes.cend(),
                                                    [&block](const SceneDraft& item) {
                                                        return item.id == block.sceneId;
                                                    });
                    if (scene != episode.scenes.cend()) {
                        sceneTitle = scene->title;
                        title += QStringLiteral(" · ") + sceneTitle;
                    }
                }
                addSource(QStringLiteral("script_block"), block.id, title, block.text);
                if (targetBlock == nullptr) {
                    targetScriptBlocks.append(QJsonObject{
                        {QStringLiteral("blockId"), block.id},
                        {QStringLiteral("episodeId"), episode.id},
                        {QStringLiteral("episodeTitle"), episode.title},
                        {QStringLiteral("sceneId"), block.sceneId},
                        {QStringLiteral("sceneTitle"), sceneTitle},
                        {QStringLiteral("blockType"), block.blockType},
                        {QStringLiteral("sortOrder"), block.sortOrder},
                        {QStringLiteral("contentSha256"), QString::fromLatin1(
                             QCryptographicHash::hash(block.text.toUtf8(),
                                                      QCryptographicHash::Sha256).toHex())}
                    });
                }
            }
        };
        if (targetBlock != nullptr) {
            appendEpisodeScript(*targetEpisode, {}, targetBlock->id);
        } else if (targetShot != nullptr) {
            appendEpisodeScript(*targetEpisode, {}, {});
        } else if (targetEpisode != nullptr) {
            appendEpisodeScript(*targetEpisode,
                                targetScene != nullptr ? targetScene->id : QString(), {});
        } else {
            for (const EpisodeDraft& episode : m_draft.episodes) {
                appendEpisodeScript(episode, {}, {});
            }
        }
    }

    const QString targetTitle = targetType == QStringLiteral("project")
                                    ? currentProjectName()
                                : targetBibleItem != nullptr ? targetBibleItem->name
                                : targetShot != nullptr ? targetShot->title
                                : targetEpisode != nullptr ? targetEpisode->title
                                : targetScene != nullptr ? targetScene->title
                                                         : targetBlock->blockType;
    QJsonObject manifest{
        {QStringLiteral("projectId"), currentProjectId()},
        {QStringLiteral("projectName"), currentProjectName()},
        {QStringLiteral("targetType"), targetType},
        {QStringLiteral("targetId"), targetId},
        {QStringLiteral("targetTitle"), targetTitle},
        {QStringLiteral("sources"), QJsonArray::fromVariantList(sources)}
    };
    if (targetBlock != nullptr) {
        manifest.insert(QStringLiteral("targetContentSha256"),
                        QString::fromLatin1(QCryptographicHash::hash(
                            targetBlock->text.toUtf8(), QCryptographicHash::Sha256).toHex()));
        manifest.insert(QStringLiteral("targetBlockType"), targetBlock->blockType);
        manifest.insert(QStringLiteral("targetSceneId"), targetBlock->sceneId);
        manifest.insert(QStringLiteral("targetSortOrder"), targetBlock->sortOrder);
    }
    if (includeScript && targetBlock == nullptr) {
        manifest.insert(QStringLiteral("targetScriptBlocks"), targetScriptBlocks);
    }
    if (targetBibleItem != nullptr) {
        manifest.insert(QStringLiteral("targetBibleItemSha256"),
                        AiBibleUpdateCandidateApplier::fingerprint(*targetBibleItem));
        manifest.insert(QStringLiteral("targetBibleItemName"), targetBibleItem->name);
        manifest.insert(QStringLiteral("targetBibleItemType"), targetBibleItem->itemType);
        manifest.insert(QStringLiteral("targetBibleItemSnapshot"), QJsonObject{
            {QStringLiteral("id"), targetBibleItem->id},
            {QStringLiteral("type"), targetBibleItem->itemType},
            {QStringLiteral("name"), targetBibleItem->name},
            {QStringLiteral("description"), targetBibleItem->description},
            {QStringLiteral("contentStatus"), targetBibleItem->contentStatus},
            {QStringLiteral("certaintyStatus"), targetBibleItem->certaintyStatus},
            {QStringLiteral("details"), QJsonObject::fromVariantMap(targetBibleItem->details)}
        });
    }
    return {
        {QStringLiteral("valid"), true},
        {QStringLiteral("targetTitle"), targetTitle},
        {QStringLiteral("contextText"), contextParts.join(QStringLiteral("\n\n"))},
        {QStringLiteral("contextManifestJson"), QString::fromUtf8(
             QJsonDocument(manifest).toJson(QJsonDocument::Compact))},
        {QStringLiteral("sources"), sources}
    };
}

QString ProjectController::prepareAiTask(const QVariantMap& values)
{
    if (!hasOpenProject()) {
        setError(QStringLiteral("请先打开作品，再准备 AI 任务。"));
        return {};
    }
    AiGenerationTaskDraft task;
    task.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    task.operation = values.value(QStringLiteral("operation")).toString();
    task.targetType = values.value(QStringLiteral("targetType")).toString();
    task.targetId = values.value(QStringLiteral("targetId")).toString();
    task.serviceId = values.value(QStringLiteral("serviceId")).toString();
    task.serviceName = values.value(QStringLiteral("serviceName")).toString();
    task.endpoint = values.value(QStringLiteral("endpoint")).toString();
    task.model = values.value(QStringLiteral("model")).toString();
    task.contextManifestJson = values.value(QStringLiteral("contextManifestJson")).toString();
    task.systemInstruction = values.value(QStringLiteral("systemInstruction")).toString();
    task.requestText = values.value(QStringLiteral("requestText")).toString();
    task.status = QStringLiteral("awaiting_confirmation");
    task.createdAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    task.updatedAt = task.createdAt;

    static const QSet<QString> operations{
        QStringLiteral("story_development"), QStringLiteral("bible_suggest"),
        QStringLiteral("bible_update_suggest"),
        QStringLiteral("script_generate"),
        QStringLiteral("script_continue"), QStringLiteral("script_rewrite"),
        QStringLiteral("script_compress"), QStringLiteral("script_expand"),
        QStringLiteral("script_polish"), QStringLiteral("script_style_adjust"),
        QStringLiteral("script_analysis"), QStringLiteral("storyboard_generate"),
        QStringLiteral("image_generate"), QStringLiteral("video_generate")};
    const bool storyOperation = task.operation == QStringLiteral("story_development");
    const bool bibleOperation = task.operation == QStringLiteral("bible_suggest");
    const bool bibleUpdateOperation = task.operation == QStringLiteral("bible_update_suggest");
    const bool analysisOperation = task.operation == QStringLiteral("script_analysis");
    const bool projectScriptGenerate = task.operation == QStringLiteral("script_generate");
    const bool projectScriptContinue = task.operation == QStringLiteral("script_continue");
    const bool storyboardGenerate = task.operation == QStringLiteral("storyboard_generate");
    const bool imageGenerate = task.operation == QStringLiteral("image_generate");
    const bool videoGenerate = task.operation == QStringLiteral("video_generate");
    const bool validTarget = bibleUpdateOperation
                                 ? task.targetType == QStringLiteral("bible_item")
                             : storyOperation || bibleOperation
                                 ? task.targetType == QStringLiteral("project")
                                       || task.targetType == QStringLiteral("episode")
                             : analysisOperation
                                 ? task.targetType == QStringLiteral("project")
                                       || task.targetType == QStringLiteral("episode")
                                       || task.targetType == QStringLiteral("scene")
                                       || task.targetType == QStringLiteral("script_block")
                             : projectScriptGenerate
                                 ? task.targetType == QStringLiteral("project")
                                       || task.targetType == QStringLiteral("episode")
                                       || task.targetType == QStringLiteral("scene")
                                       || task.targetType == QStringLiteral("script_block")
                             : projectScriptContinue
                                 ? task.targetType == QStringLiteral("project")
                                       || task.targetType == QStringLiteral("episode")
                                       || task.targetType == QStringLiteral("scene")
                                       || task.targetType == QStringLiteral("script_block")
                             : storyboardGenerate
                                 ? task.targetType == QStringLiteral("episode")
                                       || task.targetType == QStringLiteral("scene")
                                       || task.targetType == QStringLiteral("shot")
                             : imageGenerate
                                 ? task.targetType == QStringLiteral("visual_reference")
                             : videoGenerate
                                 ? task.targetType == QStringLiteral("episode")
                                       || task.targetType == QStringLiteral("shot")
                             : isScriptRewriteOperation(task.operation)
                                 ? task.targetType == QStringLiteral("script_block")
                                       || task.targetType == QStringLiteral("project")
                                       || task.targetType == QStringLiteral("episode")
                                       || task.targetType == QStringLiteral("scene")
                             : task.targetType == QStringLiteral("episode")
                                   || task.targetType == QStringLiteral("scene")
                                   || task.targetType == QStringLiteral("script_block");
    const bool validContextTarget = imageGenerate
        ? !visualReferenceSnapshot(task.targetId).isEmpty()
        : aiContextSnapshot(task.targetType, task.targetId, false, false, false)
              .value(QStringLiteral("valid")).toBool();
    if (!operations.contains(task.operation) || !validTarget || !validContextTarget) {
        setError(QStringLiteral("AI 任务目标无效或已失效。"));
        return {};
    }
    QJsonDocument manifestDocument = QJsonDocument::fromJson(task.contextManifestJson.toUtf8());
    if (videoGenerate) {
        ai::AiVideoTaskMetadata videoMetadata;
        QString videoMetadataError;
        const QJsonObject manifest = manifestDocument.object();
        if (!ai::AiVideoTaskRecordCodec::decodeTaskMetadata(
                manifest.value(QStringLiteral("videoTask")).toObject(), task.targetType,
                task.targetId, &videoMetadata, &videoMetadataError)) {
            setError(videoMetadataError.isEmpty()
                         ? QStringLiteral("视频任务必须包含有效的稳定目标和任务类型快照。")
                         : videoMetadataError);
            return {};
        }
        task.candidateText = QStringLiteral("[]");
    }
    if (isScriptRewriteOperation(task.operation)
        && task.targetType != QStringLiteral("script_block")
        && manifestDocument.object().value(QStringLiteral("targetScriptBlocks"))
               .toArray().isEmpty()) {
        setError(QStringLiteral("批量改写需要至少一个非空剧本段落，并须将剧本正文包含在上下文中。"));
        return {};
    }
    if (task.id.isEmpty() || task.operation.isEmpty() || task.serviceId.isEmpty()
        || task.serviceName.isEmpty() || task.endpoint.isEmpty() || task.model.isEmpty()
        || task.requestText.trimmed().isEmpty() || task.requestText.size() > 1000000
        || task.systemInstruction.size() > 32000 || !manifestDocument.isObject()) {
        setError(QStringLiteral("AI 任务信息不完整或请求内容过长。"));
        return {};
    }
    const QString targetTitle = values.value(QStringLiteral("targetTitle")).toString().trimmed();
    task.targetTitle = targetTitle.isEmpty()
                           ? manifestDocument.object().value(QStringLiteral("targetTitle")).toString(QStringLiteral(""))
                           : targetTitle;
    m_draft.aiGenerationTasks.prepend(task);
    emit aiGenerationTasksChanged();
    markDraftChanged();
    QString contextError;
    if (!persistDraftImmediately(&contextError)) {
        m_draft.aiGenerationTasks.removeFirst();
        emit aiGenerationTasksChanged();
        emit draftChanged();
        return {};
    }
    clearError();
    return task.id;
}

QVariantMap ProjectController::aiTask(const QString& taskId) const
{
    const AiGenerationTaskDraft* task = findAiTask(taskId);
    if (task == nullptr) {
        return {};
    }
    for (const QVariant& value : aiGenerationTasks()) {
        const QVariantMap map = value.toMap();
        if (map.value(QStringLiteral("id")).toString() == taskId) {
            return map;
        }
    }
    return {};
}

bool ProjectController::updateAiTaskRequest(const QString& taskId,
                                            const QString& systemInstruction,
                                            const QString& requestText)
{
    AiGenerationTaskDraft* task = findAiTask(taskId);
    if (task == nullptr || task->status != QStringLiteral("awaiting_confirmation")
        || requestText.trimmed().isEmpty() || requestText.size() > 1000000
        || systemInstruction.size() > 32000) {
        setError(QStringLiteral("待确认任务不存在，或请求内容无效。"));
        return false;
    }
    const AiGenerationTaskDraft previous = *task;
    task->systemInstruction = systemInstruction;
    task->requestText = requestText;
    task->updatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    emit aiGenerationTasksChanged();
    markDraftChanged();
    if (!persistDraftImmediately()) {
        *task = previous;
        emit aiGenerationTasksChanged();
        emit draftChanged();
        return false;
    }
    clearError();
    return true;
}

bool ProjectController::updateVideoTaskManifest(const QString& taskId,
                                                const QJsonObject& manifest)
{
    AiGenerationTaskDraft* task = findAiTask(taskId);
    if (task == nullptr || task->operation != QStringLiteral("video_generate")
        || task->status != QStringLiteral("awaiting_confirmation")
        || manifest.size() > 128 || QJsonDocument(manifest).toJson().size() > 1000000) {
        setError(QStringLiteral("待确认的视频任务不存在，或发送范围记录无效。"));
        return false;
    }
    ai::AiVideoTaskMetadata metadata;
    QString validationError;
    if (!ai::AiVideoTaskRecordCodec::decodeTaskMetadata(
            manifest.value(QStringLiteral("videoTask")).toObject(), task->targetType,
            task->targetId, &metadata, &validationError)
        || !manifest.value(QStringLiteral("generationBaseline")).isObject()
        || !manifest.value(QStringLiteral("request")).isObject()) {
        setError(validationError.isEmpty()
                     ? QStringLiteral("视频任务的镜头、上下文或请求快照无效。")
                     : validationError);
        return false;
    }
    const QString previous = task->contextManifestJson;
    task->contextManifestJson = QString::fromUtf8(QJsonDocument(manifest)
                                                       .toJson(QJsonDocument::Compact));
    task->updatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    emit aiGenerationTasksChanged();
    markDraftChanged();
    if (!persistDraftImmediately()) {
        task = findAiTask(taskId);
        if (task) task->contextManifestJson = previous;
        emit aiGenerationTasksChanged();
        emit draftChanged();
        return false;
    }
    clearError();
    return true;
}

bool ProjectController::setAiTaskRunning(const QString& taskId)
{
    AiGenerationTaskDraft* task = findAiTask(taskId);
    if (task == nullptr || task->status != QStringLiteral("awaiting_confirmation")) {
        setError(QStringLiteral("此 AI 任务已失效或不再等待发送确认。"));
        return false;
    }
    const AiGenerationTaskDraft previous = *task;
    task->status = QStringLiteral("running");
    auto sendingManifest = QJsonDocument::fromJson(task->contextManifestJson.toUtf8()).object();
    sendingManifest.insert(QStringLiteral("sendAttemptedAt"), QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
    task->contextManifestJson = QString::fromUtf8(QJsonDocument(sendingManifest).toJson(QJsonDocument::Compact));
    task->errorCategory.clear();
    task->errorMessage.clear();
    task->updatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    emit aiGenerationTasksChanged();
    markDraftChanged();
    if (!persistDraftImmediately()) {
        *task = previous;
        emit aiGenerationTasksChanged();
        emit draftChanged();
        return false;
    }
    clearError();
    return true;
}

bool ProjectController::completeAiTask(const QString& taskId,
                                       const QString& candidateText,
                                       const QVariantMap& usage)
{
    AiGenerationTaskDraft* task = findAiTask(taskId);
    if (task == nullptr || task->status != QStringLiteral("running")
        || candidateText.trimmed().isEmpty() || candidateText.size() > 2000000) {
        setError(QStringLiteral("AI 响应为空、过长，或任务状态已变化。"));
        return false;
    }
    task->candidateText = candidateText;
    task->usage = usage;
    task->status = QStringLiteral("succeeded");
    task->errorCategory.clear();
    task->errorMessage.clear();
    task->updatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    auto completedManifest = QJsonDocument::fromJson(task->contextManifestJson.toUtf8()).object();
    completedManifest.insert("generationCompletedAt", task->updatedAt);
    task->contextManifestJson = QString::fromUtf8(QJsonDocument(completedManifest).toJson(QJsonDocument::Compact));
    emit aiGenerationTasksChanged();
    markDraftChanged();
    return persistDraftImmediately();
}

bool ProjectController::failAiTask(const QString& taskId,
                                   const QString& category,
                                   const QString& message)
{
    AiGenerationTaskDraft* task = findAiTask(taskId);
    if (task == nullptr || task->status != QStringLiteral("running")) {
        return false;
    }
    task->status = category == QStringLiteral("cancelled")
                       ? QStringLiteral("cancelled") : QStringLiteral("failed");
    task->errorCategory = category.left(80);
    task->errorMessage = message.left(16000);
    task->updatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    emit aiGenerationTasksChanged();
    markDraftChanged();
    return persistDraftImmediately();
}

bool ProjectController::cancelAiTask(const QString& taskId)
{
    AiGenerationTaskDraft* task = findAiTask(taskId);
    if (task == nullptr || (task->status != QStringLiteral("awaiting_confirmation")
                            && task->status != QStringLiteral("running"))) {
        setError(QStringLiteral("此 AI 任务当前不能取消。"));
        return false;
    }
    task->status = QStringLiteral("cancelled");
    task->errorCategory = QStringLiteral("cancelled");
    task->errorMessage = QStringLiteral("任务已取消；若请求已提交，服务端是否已收到内容无法确认。");
    task->updatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    emit aiGenerationTasksChanged();
    markDraftChanged();
    return persistDraftImmediately();
}

bool ProjectController::updateAiTaskCandidate(const QString& taskId,
                                              const QString& candidateText)
{
    AiGenerationTaskDraft* task = findAiTask(taskId);
    if (task == nullptr || task->status != QStringLiteral("succeeded")
        || candidateText.trimmed().isEmpty() || candidateText.size() > 2000000) {
        setError(QStringLiteral("可编辑候选不存在，或候选内容为空/过长。"));
        return false;
    }
    task->candidateText = candidateText;
    task->updatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    emit aiGenerationTasksChanged();
    markDraftChanged();
    return persistDraftImmediately();
}

bool ProjectController::saveAiTaskCandidateAsScriptVersion(const QString& taskId,
                                                           int candidateIndex)
{
    return saveAiTaskCandidateVersions(taskId, candidateIndex, false);
}

bool ProjectController::saveAiTaskCandidatesAsScriptVersions(const QString& taskId)
{
    return saveAiTaskCandidateVersions(taskId, -1, true);
}

bool ProjectController::saveAiTaskCandidateVersions(const QString& taskId,
                                                    int candidateIndex,
                                                    bool allCandidates)
{
    AiGenerationTaskDraft* task = findAiTask(taskId);
    if (task == nullptr || (task->status != QStringLiteral("succeeded")
                            && task->status != QStringLiteral("accepted"))
        || (task->operation != QStringLiteral("script_generate")
            && task->operation != QStringLiteral("script_continue")
            && !isScriptRewriteOperation(task->operation))) {
        setError(QStringLiteral("只有已完成的剧本生成或改写候选可以另存为独立版本。"));
        return false;
    }

    const ProjectDraft previous = m_draft;
    QJsonObject manifest = QJsonDocument::fromJson(
        task->contextManifestJson.toUtf8()).object();
    EpisodeDraft* episode = nullptr;
    SceneDraft* scene = nullptr;
    ScriptBlockDraft* targetBlock = nullptr;
    if (task->operation == QStringLiteral("script_continue")
        && task->targetType == QStringLiteral("project")) {
        const QString continuationEpisodeId = manifest.value(
            QStringLiteral("continuationEpisodeId")).toString();
        const auto foundEpisode = std::find_if(
            m_draft.episodes.begin(), m_draft.episodes.end(),
            [&continuationEpisodeId](const EpisodeDraft& item) {
                return item.id == continuationEpisodeId;
            });
        if (foundEpisode != m_draft.episodes.end()) {
            episode = &*foundEpisode;
        }
        if (episode != nullptr && task->status == QStringLiteral("succeeded")) {
            const QVariantMap currentScriptContext = aiContextSnapshot(
                QStringLiteral("project"), currentProjectId(),
                manifest.value(QStringLiteral("continuationIncludeBrief")).toBool(),
                manifest.value(QStringLiteral("continuationIncludeBible")).toBool(), true);
            const QJsonObject currentScriptManifest = QJsonDocument::fromJson(
                currentScriptContext.value(QStringLiteral("contextManifestJson"))
                    .toString().toUtf8()).object();
            const QString currentContextSha256 = QString::fromLatin1(QCryptographicHash::hash(
                currentScriptContext.value(QStringLiteral("contextText")).toString().toUtf8(),
                QCryptographicHash::Sha256).toHex());
            if (m_draft.episodes.empty() || episode != &m_draft.episodes.back()
                || episode->title != manifest.value(
                    QStringLiteral("continuationEpisodeTitle")).toString()
                || manifest.value(QStringLiteral("continuationScriptSha256")).toString()
                       .isEmpty()
                || manifest.value(QStringLiteral("continuationScriptSha256")).toString()
                       != scriptBlockManifestFingerprint(currentScriptManifest)) {
                episode = nullptr;
            }
            if (manifest.value(QStringLiteral("continuationContextSha256")).toString()
                    .isEmpty()
                || manifest.value(QStringLiteral("continuationContextSha256")).toString()
                       != currentContextSha256) {
                episode = nullptr;
            }
        }
    } else {
        for (EpisodeDraft& item : m_draft.episodes) {
            if (task->targetType == QStringLiteral("episode") && item.id == task->targetId) {
                episode = &item;
                break;
            }
            if (task->targetType == QStringLiteral("scene")) {
                const auto found = std::find_if(item.scenes.begin(), item.scenes.end(),
                                                [&task](const SceneDraft& value) {
                                                    return value.id == task->targetId;
                                                });
                if (found != item.scenes.end()) {
                    episode = &item;
                    scene = &*found;
                    break;
                }
            }
            if (task->targetType == QStringLiteral("script_block")) {
                const auto found = std::find_if(item.scriptBlocks.begin(), item.scriptBlocks.end(),
                                                [&task](const ScriptBlockDraft& value) {
                                                    return value.id == task->targetId;
                                                });
                if (found != item.scriptBlocks.end()) {
                    episode = &item;
                    targetBlock = &*found;
                    if (!targetBlock->sceneId.isEmpty()) {
                        const auto linkedScene = std::find_if(
                            item.scenes.begin(), item.scenes.end(),
                            [&targetBlock](const SceneDraft& value) {
                                return value.id == targetBlock->sceneId;
                            });
                        if (linkedScene != item.scenes.end()) {
                            scene = &*linkedScene;
                        }
                    }
                    break;
                }
            }
        }
    }
    if (episode == nullptr) {
        setError(QStringLiteral("AI 剧本候选的目标已不存在，未创建版本。"));
        return false;
    }

    if (isScriptRewriteOperation(task->operation)
        || (task->operation == QStringLiteral("script_generate")
            && task->targetType == QStringLiteral("script_block"))) {
        if (targetBlock == nullptr || !scriptBlockMatchesManifest(*targetBlock, manifest)) {
            setError(QStringLiteral("目标剧本段落在生成后已变化；为防止保存过期版本，未创建候选版本。"));
            return false;
        }
    }

    QList<QPair<int, QString>> candidateVersions;
    if (manifest.value(QStringLiteral("candidateCount")).toInt(1) > 1
        || hasScriptCandidateEnvelope(task->candidateText)) {
        QStringList candidates;
        int selectedIndex = -1;
        QString acceptedText;
        QString candidateError;
        if (!decodeScriptCandidates(task->candidateText, &candidates, &selectedIndex,
                                    &candidateError, &acceptedText)) {
            setError(candidateError);
            return false;
        }
        if (allCandidates) {
            for (int index = 0; index < candidates.size(); ++index) {
                candidateVersions.append({index, candidates.at(index)});
            }
        } else if (!acceptedText.isEmpty()) {
            candidateVersions.append({-1, acceptedText});
        } else if (candidateIndex >= 0) {
            if (candidateIndex >= candidates.size()) {
                setError(QStringLiteral("所选剧本候选不存在，未创建版本。"));
                return false;
            }
            candidateVersions.append({candidateIndex, candidates.at(candidateIndex)});
        } else {
            candidateVersions.append({selectedIndex, candidates.at(selectedIndex)});
        }
    } else if (allCandidates || candidateIndex == -1 || candidateIndex == 0) {
        candidateVersions.append({0, task->candidateText});
    } else {
        setError(QStringLiteral("所选剧本候选不存在，未创建版本。"));
        return false;
    }
    if (candidateVersions.isEmpty()
        || std::any_of(candidateVersions.cbegin(), candidateVersions.cend(),
                       [](const QPair<int, QString>& candidate) {
                           return candidate.second.trimmed().isEmpty();
                       })) {
        setError(QStringLiteral("所选剧本候选为空，未创建版本。"));
        return false;
    }

    QJsonArray savedCandidates = manifest.value(
        QStringLiteral("savedCandidateVersions")).toArray();
    QList<QPair<int, QString>> candidatesToSave;
    for (const auto& candidate : candidateVersions) {
        const QString candidateHash = QString::fromLatin1(QCryptographicHash::hash(
            candidate.second.toUtf8(), QCryptographicHash::Sha256).toHex());
        const bool alreadySaved = std::any_of(
            savedCandidates.cbegin(), savedCandidates.cend(),
            [&candidate, &candidateHash](const QJsonValue& saved) {
                const QJsonObject record = saved.toObject();
                return record.value(QStringLiteral("candidateIndex")).toInt(-2)
                           == candidate.first
                       && record.value(QStringLiteral("candidateSha256")).toString()
                              == candidateHash;
            });
        if (!alreadySaved) {
            candidatesToSave.append(candidate);
        }
    }
    if (candidatesToSave.isEmpty()) {
        setError(allCandidates
                     ? QStringLiteral("所有剧本候选都已另存为独立版本。")
                     : QStringLiteral("此剧本候选已另存为独立版本。"));
        return false;
    }

    QString sourceVersionId;
    const QString currentScript = composeScriptText(episode->scriptBlocks);
    const bool hasCurrentScript = std::any_of(
        episode->scriptBlocks.cbegin(), episode->scriptBlocks.cend(),
        [](const ScriptBlockDraft& block) { return !block.text.trimmed().isEmpty(); });
    if (hasCurrentScript) {
        auto source = std::find_if(
            episode->scriptVersions.begin(), episode->scriptVersions.end(),
            [&episode, &currentScript](const ScriptVersionDraft& version) {
                return version.versionType == QStringLiteral("user_edit")
                       && version.language == episode->brief.language
                       && scriptVersionText(version.blocks) == currentScript;
            });
        if (source == episode->scriptVersions.end()) {
            ScriptVersionDraft snapshot;
            snapshot.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            snapshot.language = episode->brief.language;
            snapshot.versionType = QStringLiteral("user_edit");
            snapshot.contentStatus = episode->contentStatus == QStringLiteral("confirmed")
                                         ? QStringLiteral("confirmed")
                                         : QStringLiteral("draft");
            for (const ScriptBlockDraft& block : episode->scriptBlocks) {
                ScriptBlockDraft copy = block;
                copy.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
                snapshot.blocks.append(copy);
            }
            sourceVersionId = snapshot.id;
            episode->scriptVersions.append(snapshot);
        } else {
            sourceVersionId = source->id;
        }
    }

    for (const auto& candidate : candidatesToSave) {
        const QString& candidateText = candidate.second;
        ScriptVersionDraft candidateVersion;
        candidateVersion.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        candidateVersion.language = episode->brief.language;
        candidateVersion.versionType = QStringLiteral("generated_candidate");
        candidateVersion.contentStatus = QStringLiteral("candidate");
        candidateVersion.sourceVersionId = sourceVersionId;
        for (const ScriptBlockDraft& block : episode->scriptBlocks) {
            ScriptBlockDraft copy = block;
            copy.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            copy.contentStatus = QStringLiteral("suggestion");
            candidateVersion.blocks.append(copy);
        }

        if (isScriptRewriteOperation(task->operation)) {
            // 版本内使用新身份，按同一顺序匹配源段落。
            const auto sourceBlock = std::find_if(
                episode->scriptBlocks.cbegin(), episode->scriptBlocks.cend(),
                [&task](const ScriptBlockDraft& value) { return value.id == task->targetId; });
            if (sourceBlock == episode->scriptBlocks.cend()) {
                setError(QStringLiteral("AI 剧本候选目标已不存在，未创建版本。"));
                m_draft = previous;
                return false;
            }
            const int sourceIndex = std::distance(episode->scriptBlocks.cbegin(), sourceBlock);
            if (sourceIndex < 0 || sourceIndex >= candidateVersion.blocks.size()) {
                setError(QStringLiteral("无法将剧本候选映射到独立版本。"));
                m_draft = previous;
                return false;
            }
            auto block = candidateVersion.blocks.begin() + sourceIndex;
            block->text = candidateText;
        } else if (task->operation == QStringLiteral("script_continue")
                   && task->targetType == QStringLiteral("project")
                   && task->status == QStringLiteral("accepted")) {
            // 已采纳的全剧续写已包含在当前剧本副本中，另存时不重复追加。
        } else {
            const QString sceneId = scene != nullptr ? scene->id : QString();
            auto emptyBlock = std::find_if(
                candidateVersion.blocks.begin(), candidateVersion.blocks.end(),
                [&sceneId](const ScriptBlockDraft& block) {
                    return block.sceneId == sceneId
                           && block.blockType == QStringLiteral("unstructured_text")
                           && block.text.trimmed().isEmpty();
                });
            if (emptyBlock != candidateVersion.blocks.end()) {
                emptyBlock->text = candidateText;
                emptyBlock->contentStatus = QStringLiteral("suggestion");
            } else {
                ScriptBlockDraft block;
                block.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
                block.sceneId = sceneId;
                block.blockType = QStringLiteral("unstructured_text");
                block.text = candidateText;
                block.sortOrder = candidateVersion.blocks.size();
                block.contentStatus = QStringLiteral("suggestion");
                candidateVersion.blocks.append(block);
            }
        }

        episode->scriptVersions.append(candidateVersion);
        const QString candidateHash = QString::fromLatin1(QCryptographicHash::hash(
            candidateText.toUtf8(), QCryptographicHash::Sha256).toHex());
        savedCandidates.append(QJsonObject{
            {QStringLiteral("candidateIndex"), candidate.first},
            {QStringLiteral("candidateSha256"), candidateHash},
            {QStringLiteral("versionId"), candidateVersion.id}
        });
    }
    manifest.insert(QStringLiteral("savedCandidateVersions"), savedCandidates);
    task->contextManifestJson = QString::fromUtf8(
        QJsonDocument(manifest).toJson(QJsonDocument::Compact));
    task->updatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    emit draftChanged();
    markDraftChanged();
    if (!persistDraftImmediately()) {
        m_draft = previous;
        emit draftChanged();
        return false;
    }
    clearError();
    return true;
}

bool ProjectController::acceptAiTask(const QString& taskId)
{
    AiGenerationTaskDraft* task = findAiTask(taskId);
    if (task == nullptr || task->status != QStringLiteral("succeeded")) {
        setError(QStringLiteral("只有已完成且待确认的 AI 候选可以采纳。"));
        return false;
    }
    if (task->operation == QStringLiteral("script_analysis")) {
        setError(QStringLiteral("分析与建议不会自动写入剧本，请复制所需内容后自行编辑。"));
        return false;
    }
    if (task->operation == QStringLiteral("bible_suggest")
        || task->operation == QStringLiteral("bible_update_suggest")) {
        setError(QStringLiteral("创作圣经候选需逐项选择后采纳。"));
        return false;
    }

    const ProjectDraft previous = m_draft;
    const auto findEpisode = [this](const QString& id) -> EpisodeDraft* {
        const auto found = std::find_if(m_draft.episodes.begin(), m_draft.episodes.end(),
                                        [&id](const EpisodeDraft& episode) {
                                            return episode.id == id;
                                        });
        return found == m_draft.episodes.end() ? nullptr : &*found;
    };
    if (task->operation == QStringLiteral("story_development")) {
        const QJsonDocument candidate = QJsonDocument::fromJson(task->candidateText.toUtf8());
        if (!candidate.isObject()) {
            setError(QStringLiteral("故事发展候选不是有效 JSON 对象，正式内容未改变。"));
            return false;
        }
        const QJsonObject candidateRoot = candidate.object();
        const QJsonObject fields = candidateRoot.value(QStringLiteral("values")).isObject()
                                       ? candidateRoot.value(QStringLiteral("values")).toObject()
                                       : candidateRoot;
        QSet<QString> selectedFields;
        const QJsonValue selection = candidateRoot.value(QStringLiteral("selected"));
        if (selection.isArray()) {
            for (const QJsonValue& value : selection.toArray()) {
                if (value.isString()) {
                    selectedFields.insert(value.toString());
                }
            }
        } else {
            for (auto field = fields.begin(); field != fields.end(); ++field) {
                selectedFields.insert(field.key());
            }
        }
        CreativeBrief* brief = nullptr;
        if (task->targetType == QStringLiteral("project")) {
            brief = &m_draft.brief;
        } else if (task->targetType == QStringLiteral("episode")) {
            EpisodeDraft* episode = findEpisode(task->targetId);
            brief = episode == nullptr ? nullptr : &episode->brief;
        }
        if (brief == nullptr) {
            setError(QStringLiteral("故事发展候选的目标已不存在，正式内容未改变。"));
            return false;
        }
        static const QHash<QString, QString CreativeBrief::*> fieldsByName{
            {QStringLiteral("theme"), &CreativeBrief::theme},
            {QStringLiteral("storySynopsis"), &CreativeBrief::storySynopsis},
            {QStringLiteral("centralConflict"), &CreativeBrief::centralConflict},
            {QStringLiteral("characterRelationships"), &CreativeBrief::characterRelationships},
            {QStringLiteral("endingDirection"), &CreativeBrief::endingDirection},
            {QStringLiteral("episodeOutline"), &CreativeBrief::episodeOutline},
            {QStringLiteral("sceneOutline"), &CreativeBrief::sceneOutline}
        };
        bool hasValue = false;
        for (auto field = fieldsByName.cbegin(); field != fieldsByName.cend(); ++field) {
            if (!selectedFields.contains(field.key())) {
                continue;
            }
            const QJsonValue value = fields.value(field.key());
            if (value.isUndefined()) {
                continue;
            }
            if (!value.isString()) {
                m_draft = previous;
                setError(QStringLiteral("故事发展候选包含非文本字段，正式内容未改变。"));
                return false;
            }
            const QString text = value.toString().trimmed();
            if (!text.isEmpty()) {
                brief->*(field.value()) = text;
                hasValue = true;
            }
        }
        if (!hasValue) {
            setError(QStringLiteral("故事发展候选没有可采纳的已知字段。"));
            return false;
        }
        if (task->targetType == QStringLiteral("project")) {
            invalidateConfirmation();
        } else {
            invalidateConfirmation(findEpisode(task->targetId));
        }
    } else if (task->operation == QStringLiteral("script_generate")
               && task->targetType == QStringLiteral("project")) {
        QString applyError;
        if (!AiProjectScriptCandidateApplier::apply(m_draft, *task, &applyError)) {
            setError(applyError);
            return false;
        }
    } else if (isScriptRewriteOperation(task->operation)
               && task->targetType != QStringLiteral("script_block")) {
        QStringList affectedEpisodeIds;
        QString applyError;
        if (!AiBatchScriptCandidateApplier::apply(
                m_draft, *task, &affectedEpisodeIds, &applyError)) {
            setError(applyError);
            return false;
        }
        for (EpisodeDraft& episode : m_draft.episodes) {
            if (affectedEpisodeIds.contains(episode.id)) {
                episode.scriptText = composeScriptText(episode.scriptBlocks);
                invalidateConfirmation(&episode);
            }
        }
    } else {
        EpisodeDraft* episode = nullptr;
        SceneDraft* scene = nullptr;
        ScriptBlockDraft* block = nullptr;
        if (task->operation == QStringLiteral("script_continue")
            && task->targetType == QStringLiteral("project")) {
            const QJsonObject taskManifest = QJsonDocument::fromJson(
                task->contextManifestJson.toUtf8()).object();
            const QVariantMap currentScriptContext = aiContextSnapshot(
                QStringLiteral("project"), currentProjectId(),
                taskManifest.value(QStringLiteral("continuationIncludeBrief")).toBool(),
                taskManifest.value(QStringLiteral("continuationIncludeBible")).toBool(), true);
            const QJsonObject currentScriptManifest = QJsonDocument::fromJson(
                currentScriptContext.value(QStringLiteral("contextManifestJson"))
                    .toString().toUtf8()).object();
            const QString currentContextSha256 = QString::fromLatin1(QCryptographicHash::hash(
                currentScriptContext.value(QStringLiteral("contextText")).toString().toUtf8(),
                QCryptographicHash::Sha256).toHex());
            if (task->targetId != currentProjectId() || m_draft.episodes.empty()
                || taskManifest.value(QStringLiteral("continuationEpisodeId")).toString()
                       != m_draft.episodes.back().id
                || taskManifest.value(QStringLiteral("continuationEpisodeTitle")).toString()
                       != m_draft.episodes.back().title
                || taskManifest.value(QStringLiteral("continuationScriptSha256")).toString()
                       .isEmpty()
                || taskManifest.value(QStringLiteral("continuationScriptSha256")).toString()
                       != scriptBlockManifestFingerprint(currentScriptManifest)) {
                setError(QStringLiteral("全剧续写目标已失效，正式内容未改变。"));
                return false;
            }
            if (taskManifest.value(QStringLiteral("continuationContextSha256")).toString()
                    .isEmpty()
                || taskManifest.value(QStringLiteral("continuationContextSha256")).toString()
                       != currentContextSha256) {
                setError(QStringLiteral("全剧续写所依据的简报或设定已变化，请重新生成候选。"));
                return false;
            }
            episode = &m_draft.episodes.back();
        }
        for (EpisodeDraft& item : m_draft.episodes) {
            if (task->targetType == QStringLiteral("episode") && item.id == task->targetId) {
                episode = &item;
                break;
            }
            if (task->targetType == QStringLiteral("scene")) {
                const auto found = std::find_if(item.scenes.begin(), item.scenes.end(),
                                                [&task](const SceneDraft& value) {
                                                    return value.id == task->targetId;
                                                });
                if (found != item.scenes.end()) {
                    episode = &item;
                    scene = &*found;
                    break;
                }
            }
            if (task->targetType == QStringLiteral("script_block")) {
                const auto found = std::find_if(item.scriptBlocks.begin(), item.scriptBlocks.end(),
                                                [&task](const ScriptBlockDraft& value) {
                                                    return value.id == task->targetId;
                                                });
                if (found != item.scriptBlocks.end()) {
                    episode = &item;
                    block = &*found;
                    if (!block->sceneId.isEmpty()) {
                        const auto linkedScene = std::find_if(
                            item.scenes.begin(), item.scenes.end(),
                            [&block](const SceneDraft& value) {
                                return value.id == block->sceneId;
                            });
                        if (linkedScene != item.scenes.end()) {
                            scene = &*linkedScene;
                        }
                    }
                    break;
                }
            }
        }
        if (episode == nullptr) {
            setError(QStringLiteral("AI 剧本候选目标已不存在，正式内容未改变。"));
            return false;
        }
        if (task->operation == QStringLiteral("script_continue")
            && task->targetType != QStringLiteral("project")) {
            const QJsonObject taskManifest = QJsonDocument::fromJson(
                task->contextManifestJson.toUtf8()).object();
            const QVariantMap currentContext = aiContextSnapshot(
                task->targetType, task->targetId,
                taskManifest.value(QStringLiteral("continuationIncludeBrief")).toBool(),
                taskManifest.value(QStringLiteral("continuationIncludeBible")).toBool(), true);
            if (!currentContext.value(QStringLiteral("valid")).toBool()) {
                setError(QStringLiteral("剧本续写目标已失效，正式内容未改变。"));
                return false;
            }
            const QString currentContextSha256 = QString::fromLatin1(QCryptographicHash::hash(
                currentContext.value(QStringLiteral("contextText")).toString().toUtf8(),
                QCryptographicHash::Sha256).toHex());
            if (taskManifest.value(QStringLiteral("continuationContextSha256")).toString()
                    .isEmpty()
                || taskManifest.value(QStringLiteral("continuationContextSha256")).toString()
                       != currentContextSha256
                || task->targetTitle != currentContext.value(
                       QStringLiteral("targetTitle")).toString()) {
                setError(QStringLiteral("剧本续写所依据的目标、简报、设定或正文已变化，请重新生成候选。"));
                return false;
            }
            const QJsonObject currentManifest = QJsonDocument::fromJson(
                currentContext.value(QStringLiteral("contextManifestJson")).toString()
                    .toUtf8()).object();
            const QString currentTargetSha256 = task->targetType
                    == QStringLiteral("script_block")
                ? currentManifest.value(QStringLiteral("targetContentSha256")).toString()
                : scriptBlockManifestFingerprint(currentManifest);
            if (taskManifest.value(QStringLiteral("continuationTargetSha256")).toString()
                    .isEmpty()
                || taskManifest.value(QStringLiteral("continuationTargetSha256")).toString()
                       != currentTargetSha256) {
                setError(QStringLiteral("剧本续写的目标段落或顺序已变化，请重新生成候选。"));
                return false;
            }
        }
        const auto preserveCurrentScriptVersion = [episode] {
            const bool hasText = std::any_of(
                episode->scriptBlocks.cbegin(), episode->scriptBlocks.cend(),
                [](const ScriptBlockDraft& item) { return !item.text.trimmed().isEmpty(); });
            if (!hasText) {
                return;
            }
            ScriptVersionDraft backup;
            backup.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            backup.language = episode->brief.language;
            backup.versionType = QStringLiteral("user_edit");
            backup.contentStatus = episode->contentStatus == QStringLiteral("confirmed")
                                       ? QStringLiteral("confirmed")
                                       : QStringLiteral("draft");
            for (const ScriptBlockDraft& current : episode->scriptBlocks) {
                ScriptBlockDraft block = current;
                block.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
                backup.blocks.append(block);
            }
            episode->scriptVersions.append(backup);
        };
        if (isScriptRewriteOperation(task->operation)
            || (task->operation == QStringLiteral("script_generate") && block != nullptr)) {
            if (block == nullptr) {
                setError(QStringLiteral("目标写入候选必须指向一个有效剧本段落，正式内容未改变。"));
                return false;
            }
            const QJsonObject manifest = QJsonDocument::fromJson(
                task->contextManifestJson.toUtf8()).object();
            if (!scriptBlockMatchesManifest(*block, manifest)) {
                setError(QStringLiteral("目标剧本段落或关联在生成后已变化；为防止覆盖新内容，请重新生成。"));
                return false;
            }
            QString acceptedScriptText = task->candidateText;
            if (manifest.value(QStringLiteral("candidateCount")).toInt(1) > 1
                || hasScriptCandidateEnvelope(task->candidateText)) {
                QStringList candidates;
                int selectedIndex = -1;
                QString acceptedText;
                QString candidateError;
                if (!decodeScriptCandidates(task->candidateText, &candidates,
                                            &selectedIndex, &candidateError,
                                            &acceptedText)) {
                    setError(candidateError + QStringLiteral("正式内容未改变。"));
                    return false;
                }
                acceptedScriptText = acceptedText.isEmpty()
                                         ? candidates.at(selectedIndex) : acceptedText;
            }
            preserveCurrentScriptVersion();
            block->text = acceptedScriptText;
            block->contentStatus = QStringLiteral("draft");
        } else {
            if (task->operation != QStringLiteral("script_generate")
                && task->operation != QStringLiteral("script_continue")) {
                setError(QStringLiteral("此 AI 候选操作不支持写入剧本。"));
                return false;
            }
            QString acceptedScriptText = task->candidateText;
            if (task->operation == QStringLiteral("script_generate")) {
                const QJsonObject manifest = QJsonDocument::fromJson(
                    task->contextManifestJson.toUtf8()).object();
                if (manifest.value(QStringLiteral("candidateCount")).toInt(1) > 1
                    || hasScriptCandidateEnvelope(task->candidateText)) {
                    QStringList candidates;
                    int selectedIndex = -1;
                    QString acceptedText;
                    QString candidateError;
                    if (!decodeScriptCandidates(task->candidateText, &candidates,
                                                &selectedIndex, &candidateError,
                                                &acceptedText)) {
                        setError(candidateError + QStringLiteral("正式内容未改变。"));
                        return false;
                    }
                    acceptedScriptText = acceptedText.isEmpty()
                                             ? candidates.at(selectedIndex) : acceptedText;
                }
            }
            preserveCurrentScriptVersion();
            if (task->operation == QStringLiteral("script_generate") && block != nullptr) {
                block->text = acceptedScriptText;
                block->contentStatus = QStringLiteral("draft");
            } else if (task->operation == QStringLiteral("script_continue")) {
                const QString targetBlockId = task->targetId;
                normalizeScriptBlockOrder(&episode->scriptBlocks);
                qsizetype insertionIndex = episode->scriptBlocks.size();
                if (block != nullptr) {
                    const auto target = std::find_if(
                        episode->scriptBlocks.cbegin(), episode->scriptBlocks.cend(),
                        [&targetBlockId](const ScriptBlockDraft& item) {
                            return item.id == targetBlockId;
                        });
                    if (target != episode->scriptBlocks.cend()) {
                        insertionIndex = std::distance(episode->scriptBlocks.cbegin(), target) + 1;
                    }
                } else if (scene != nullptr) {
                    bool foundSceneBlock = false;
                    for (qsizetype index = 0; index < episode->scriptBlocks.size(); ++index) {
                        if (episode->scriptBlocks.at(index).sceneId == scene->id) {
                            insertionIndex = index + 1;
                            foundSceneBlock = true;
                        }
                    }
                    if (!foundSceneBlock) {
                        const auto targetScene = std::find_if(
                            episode->scenes.cbegin(), episode->scenes.cend(),
                            [&scene](const SceneDraft& item) { return item.id == scene->id; });
                        if (targetScene != episode->scenes.cend()) {
                            const qsizetype targetSceneIndex = std::distance(
                                episode->scenes.cbegin(), targetScene);
                            for (qsizetype index = 0; index < episode->scriptBlocks.size(); ++index) {
                                const QString otherSceneId = episode->scriptBlocks.at(index).sceneId;
                                const auto otherScene = std::find_if(
                                    episode->scenes.cbegin(), episode->scenes.cend(),
                                    [&otherSceneId](const SceneDraft& item) {
                                        return item.id == otherSceneId;
                                    });
                                if (otherScene != episode->scenes.cend()
                                    && std::distance(episode->scenes.cbegin(), otherScene)
                                           > targetSceneIndex) {
                                    insertionIndex = index;
                                    break;
                                }
                            }
                        }
                    }
                }
                ScriptBlockDraft newBlock;
                newBlock.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
                newBlock.sceneId = scene != nullptr ? scene->id : QString();
                newBlock.blockType = QStringLiteral("unstructured_text");
                newBlock.text = acceptedScriptText;
                newBlock.sortOrder = static_cast<int>(insertionIndex);
                episode->scriptBlocks.insert(insertionIndex, newBlock);
                normalizeScriptBlockOrder(&episode->scriptBlocks);
            } else {
                const QString sceneId = scene != nullptr ? scene->id : QString();
                auto emptyBlock = std::find_if(
                    episode->scriptBlocks.begin(), episode->scriptBlocks.end(),
                    [&sceneId](const ScriptBlockDraft& item) {
                        return item.sceneId == sceneId
                               && item.blockType == QStringLiteral("unstructured_text")
                               && item.text.trimmed().isEmpty();
                    });
                if (emptyBlock != episode->scriptBlocks.end()) {
                    emptyBlock->text = acceptedScriptText;
                    emptyBlock->contentStatus = QStringLiteral("draft");
                } else {
                    ScriptBlockDraft newBlock;
                    newBlock.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
                    newBlock.sceneId = sceneId;
                    newBlock.blockType = QStringLiteral("unstructured_text");
                    newBlock.text = acceptedScriptText;
                    newBlock.sortOrder = episode->scriptBlocks.size();
                    episode->scriptBlocks.append(newBlock);
                }
            }
        }
        episode->scriptText = composeScriptText(episode->scriptBlocks);
        invalidateConfirmation(episode);
    }

    task = findAiTask(taskId);
    task->status = QStringLiteral("accepted");
    task->updatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    emit aiGenerationTasksChanged();
    markDraftChanged();
    QString saveError;
    if (!persistDraftImmediately(&saveError)) {
        m_draft = previous;
        emit aiGenerationTasksChanged();
        emit draftChanged();
        return false;
    }
    clearError();
    return true;
}

bool ProjectController::acceptAiBibleCandidates(const QString& taskId,
                                                const QString& candidatesJson)
{
    AiGenerationTaskDraft* task = findAiTask(taskId);
    if (task == nullptr || task->operation != QStringLiteral("bible_suggest")
        || task->status != QStringLiteral("succeeded")) {
        setError(QStringLiteral("只有已完成且待处理的创作圣经候选可以采纳。"));
        return false;
    }
    const QJsonDocument document = QJsonDocument::fromJson(candidatesJson.toUtf8());
    if (!document.isObject() || !document.object().value(QStringLiteral("items")).isArray()) {
        setError(QStringLiteral("创作圣经候选结构无效，正式设定未改变。"));
        return false;
    }
    const ProjectDraft previous = m_draft;
    QString applyError;
    if (!AiBibleCandidateApplier::apply(
            m_draft, task->targetType, task->targetId,
            document.object().value(QStringLiteral("items")).toArray(), &applyError)) {
        setError(applyError);
        return false;
    }
    task = findAiTask(taskId);
    task->status = QStringLiteral("accepted");
    task->updatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    EpisodeDraft* targetEpisode = nullptr;
    if (task->targetType == QStringLiteral("episode")) {
        const auto episode = std::find_if(m_draft.episodes.begin(), m_draft.episodes.end(),
                                          [task](const EpisodeDraft& item) {
                                              return item.id == task->targetId;
                                          });
        if (episode != m_draft.episodes.end()) {
            targetEpisode = &*episode;
        }
    }
    invalidateConfirmation(targetEpisode);
    markDraftChanged();
    QString saveError;
    if (!persistDraftImmediately(&saveError)) {
        m_draft = previous;
        emit aiGenerationTasksChanged();
        emit draftChanged();
        return false;
    }
    clearError();
    return true;
}

bool ProjectController::acceptAiBibleUpdateCandidates(const QString& taskId,
                                                       const QString& candidatesJson)
{
    AiGenerationTaskDraft* task = findAiTask(taskId);
    if (task == nullptr || task->operation != QStringLiteral("bible_update_suggest")
        || task->targetType != QStringLiteral("bible_item")
        || task->status != QStringLiteral("succeeded")) {
        setError(QStringLiteral("只有已完成且待确认的既有创作圣经修改候选可以采纳。"));
        return false;
    }
    const QJsonDocument document = QJsonDocument::fromJson(candidatesJson.toUtf8());
    if (!document.isObject() || !document.object().value(QStringLiteral("items")).isArray()) {
        setError(QStringLiteral("创作圣经修改候选结构无效，正式设定未改变。"));
        return false;
    }
    const QJsonObject manifest = QJsonDocument::fromJson(
        task->contextManifestJson.toUtf8()).object();
    const QString expectedFingerprint = manifest.value(
        QStringLiteral("targetBibleItemSha256")).toString();
    const ProjectDraft previous = m_draft;
    QString applyError;
    if (!AiBibleUpdateCandidateApplier::apply(
            m_draft, task->targetId, expectedFingerprint,
            document.object().value(QStringLiteral("items")).toArray(), &applyError)) {
        setError(applyError);
        return false;
    }
    task = findAiTask(taskId);
    task->candidateText = candidatesJson;
    task->status = QStringLiteral("accepted");
    task->updatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    invalidateBibleReferences(task->targetId);
    markDraftChanged();
    QString saveError;
    if (!persistDraftImmediately(&saveError)) {
        m_draft = previous;
        emit aiGenerationTasksChanged();
        emit draftChanged();
        return false;
    }
    clearError();
    return true;
}

bool ProjectController::rejectAiTask(const QString& taskId)
{
    AiGenerationTaskDraft* task = findAiTask(taskId);
    if (task == nullptr || task->status != QStringLiteral("succeeded")) {
        setError(QStringLiteral("只有已完成且待处理的 AI 候选可以拒绝。"));
        return false;
    }
    task->status = QStringLiteral("rejected");
    task->updatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    emit aiGenerationTasksChanged();
    markDraftChanged();
    return persistDraftImmediately();
}

bool ProjectController::createBibleItem(const QString& itemType,
                                        const QString& name,
                                        const QString& description)
{
    if (!hasOpenProject()) {
        setError(QStringLiteral("请先打开作品，再维护全剧角色和地点。"));
        return false;
    }
    if (!biblecatalog::isItemType(itemType)) {
        setError(QStringLiteral("全剧设定类型无效。"));
        return false;
    }
    const QString normalizedName = name.trimmed();
    if (normalizedName.isEmpty()) {
        setError(QStringLiteral("角色或地点名称不能为空。"));
        return false;
    }
    const QString identity = biblecatalog::identityKey(itemType, normalizedName, {});
    const auto duplicate = std::find_if(
        m_draft.bibleItems.cbegin(), m_draft.bibleItems.cend(),
        [&identity](const BibleItemDraft& item) {
            return biblecatalog::identityKey(item.itemType, item.name, item.details) == identity;
        });
    if (duplicate != m_draft.bibleItems.cend()) {
        setError(QStringLiteral("同类型、同语言方向的全剧设定中已有同名条目。"));
        return false;
    }

    BibleItemDraft item;
    item.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    item.itemType = itemType;
    item.name = normalizedName;
    item.description = description.isNull() ? QStringLiteral("") : description;
    item.certaintyStatus = QStringLiteral("provisional");
    m_draft.bibleItems.append(item);
    invalidateConfirmation();
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::updateBibleItem(const QString& itemId,
                                        const QString& name,
                                        const QString& description)
{
    const auto found = std::find_if(
        m_draft.bibleItems.begin(), m_draft.bibleItems.end(),
        [&itemId](const BibleItemDraft& item) { return item.id == itemId; });
    if (found == m_draft.bibleItems.end()) {
        setError(QStringLiteral("所选全剧设定不存在。"));
        return false;
    }
    if (found->certaintyStatus == QStringLiteral("immutable")) {
        setError(QStringLiteral("此设定标记为禁止改变；请先调整设定状态，再编辑内容。"));
        return false;
    }
    const QString normalizedName = name.trimmed();
    if (normalizedName.isEmpty()) {
        setError(QStringLiteral("角色或地点名称不能为空。"));
        return false;
    }
    const QString identity = biblecatalog::identityKey(found->itemType, normalizedName, found->details);
    const auto duplicate = std::find_if(
        m_draft.bibleItems.cbegin(), m_draft.bibleItems.cend(),
        [&itemId, &identity](const BibleItemDraft& item) {
            return item.id != itemId
                   && biblecatalog::identityKey(item.itemType, item.name, item.details) == identity;
        });
    if (duplicate != m_draft.bibleItems.cend()) {
        setError(QStringLiteral("同类型、同语言方向的全剧设定中已有同名条目。"));
        return false;
    }
    const QString normalizedDescription = description.isNull() ? QStringLiteral("") : description;
    if (found->name == normalizedName && found->description == normalizedDescription) {
        return true;
    }
    found->name = normalizedName;
    found->description = normalizedDescription;
    invalidateBibleReferences(itemId);
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::updateBibleItemDetail(const QString& itemId,
                                              const QString& field,
                                              const QString& value)
{
    auto found = std::find_if(
        m_draft.bibleItems.begin(), m_draft.bibleItems.end(),
        [&itemId](const BibleItemDraft& item) { return item.id == itemId; });
    if (found == m_draft.bibleItems.end()) {
        setError(QStringLiteral("所选创作圣经设定不存在。"));
        return false;
    }
    if (found->certaintyStatus == QStringLiteral("immutable")) {
        setError(QStringLiteral("此设定标记为禁止改变；请先调整设定状态，再编辑内容。"));
        return false;
    }
    if (!biblecatalog::isDetailField(found->itemType, field)) {
        setError(QStringLiteral("创作圣经字段与设定类型不匹配。"));
        return false;
    }
    if (found->itemType == QStringLiteral("localization_term")
        && (field == QStringLiteral("sourceLanguage") || field == QStringLiteral("targetLanguage"))) {
        auto proposedDetails = found->details;
        proposedDetails.insert(field, value);
        const QString identity = biblecatalog::identityKey(found->itemType, found->name, proposedDetails);
        const auto duplicate = std::find_if(
            m_draft.bibleItems.cbegin(), m_draft.bibleItems.cend(),
            [&itemId, &identity](const BibleItemDraft& item) {
                return item.id != itemId
                       && biblecatalog::identityKey(item.itemType, item.name, item.details) == identity;
            });
        if (duplicate != m_draft.bibleItems.cend()) {
            setError(QStringLiteral("同一原文、源语言和目标语言已有本地化词条。"));
            return false;
        }
    }
    if (found->details.value(field).toString() == value) {
        return true;
    }
    found->details.insert(field, value);
    invalidateBibleReferences(itemId);
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::setBibleItemCertaintyStatus(const QString& itemId,
                                                    const QString& status)
{
    auto found = std::find_if(
        m_draft.bibleItems.begin(), m_draft.bibleItems.end(),
        [&itemId](const BibleItemDraft& item) { return item.id == itemId; });
    if (found == m_draft.bibleItems.end()) {
        setError(QStringLiteral("所选创作圣经设定不存在。"));
        return false;
    }
    if (!biblecatalog::isCertaintyStatus(status)) {
        setError(QStringLiteral("创作圣经设定状态无效。"));
        return false;
    }
    if (found->certaintyStatus == status) {
        return true;
    }
    found->certaintyStatus = status;
    invalidateBibleReferences(itemId);
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::addBibleItemReference(const QString& itemId,
                                              const QString& source,
                                              const QString& purpose)
{
    auto found = std::find_if(
        m_draft.bibleItems.begin(), m_draft.bibleItems.end(),
        [&itemId](const BibleItemDraft& item) { return item.id == itemId; });
    if (found == m_draft.bibleItems.end()) {
        setError(QStringLiteral("所选创作圣经设定不存在。"));
        return false;
    }
    if (found->certaintyStatus == QStringLiteral("immutable")) {
        setError(QStringLiteral("此设定标记为禁止改变；请先调整设定状态，再添加参考资料。"));
        return false;
    }
    const QString normalizedSource = source.trimmed();
    const QString normalizedPurpose = purpose.trimmed();
    if (normalizedSource.isEmpty() || normalizedPurpose.isEmpty()) {
        setError(QStringLiteral("参考资料需要填写来源和用途。"));
        return false;
    }
    found->references.append({normalizedSource, normalizedPurpose});
    invalidateBibleReferences(itemId);
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::removeBibleItemReference(const QString& itemId, int index)
{
    auto found = std::find_if(
        m_draft.bibleItems.begin(), m_draft.bibleItems.end(),
        [&itemId](const BibleItemDraft& item) { return item.id == itemId; });
    if (found == m_draft.bibleItems.end() || index < 0 || index >= found->references.size()) {
        setError(QStringLiteral("所选参考资料不存在。"));
        return false;
    }
    if (found->certaintyStatus == QStringLiteral("immutable")) {
        setError(QStringLiteral("此设定标记为禁止改变；请先调整设定状态，再移除参考资料。"));
        return false;
    }
    found->references.removeAt(index);
    invalidateBibleReferences(itemId);
    clearError();
    markDraftChanged();
    return true;
}

QVariantList ProjectController::bibleItemHistory(const QString& itemId)
{
    if (std::none_of(m_draft.bibleItems.cbegin(), m_draft.bibleItems.cend(),
                     [&itemId](const BibleItemDraft& item) { return item.id == itemId; })) {
        setError(QStringLiteral("所选创作圣经设定不存在。"));
        return {};
    }
    QString error;
    QVariantList history = m_repository.loadHistory(QStringLiteral("bible_item"), itemId, &error);
    if (!error.isEmpty()) {
        setError(error);
    }
    return history;
}

bool ProjectController::removeBibleItem(const QString& itemId)
{
    const auto found = std::find_if(
        m_draft.bibleItems.begin(), m_draft.bibleItems.end(),
        [&itemId](const BibleItemDraft& item) { return item.id == itemId; });
    if (found == m_draft.bibleItems.end()) {
        setError(QStringLiteral("所选全剧设定不存在。"));
        return false;
    }
    if (found->certaintyStatus == QStringLiteral("immutable")) {
        setError(QStringLiteral("此设定标记为禁止改变；请先调整设定状态，再删除条目。"));
        return false;
    }
    invalidateBibleReferences(itemId);
    for (EpisodeDraft& episode : m_draft.episodes) {
        episode.bibleItemIds.removeAll(itemId);
        for (SceneDraft& scene : episode.scenes) {
            if (scene.bibleItemIds.removeAll(itemId) > 0) scene.contentStatus = QStringLiteral("draft");
        }
        for (ShotDraft& shot : episode.shots) {
            shot.bibleItemIds.removeAll(itemId);
        }
        for (VisualReferenceDraft& reference : episode.visualReferences) {
            reference.bibleItemIds.removeAll(itemId);
        }
    }
    m_draft.bibleItems.erase(found);
    m_draft.voiceProfiles.removeIf([&](const auto& profile) { return profile.characterId == itemId; });
    invalidateConfirmation();
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::setEpisodeBibleReference(const QString& itemId, bool referenced)
{
    EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        setError(QStringLiteral("请先打开作品并选择剧集。"));
        return false;
    }
    const auto item = std::find_if(
        m_draft.bibleItems.cbegin(), m_draft.bibleItems.cend(),
        [&itemId](const BibleItemDraft& bibleItem) { return bibleItem.id == itemId; });
    if (item == m_draft.bibleItems.cend()) {
        setError(QStringLiteral("所选全剧设定不存在。"));
        return false;
    }
    const bool currentlyReferenced = episode->bibleItemIds.contains(itemId);
    if (currentlyReferenced == referenced) {
        return true;
    }
    if (referenced) {
        episode->bibleItemIds.append(itemId);
    } else {
        episode->bibleItemIds.removeAll(itemId);
    }
    invalidateConfirmation(episode);
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::acceptEpisodeSuggestions()
{
    EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        setError(QStringLiteral("请先打开作品并选择剧集。"));
        return false;
    }
    bool changed = false;
    if (episode->contentStatus == QStringLiteral("suggestion")) {
        episode->contentStatus = QStringLiteral("draft");
        changed = true;
    }
    for (SceneDraft& scene : episode->scenes) {
        if (scene.contentStatus == QStringLiteral("suggestion")) {
            scene.contentStatus = QStringLiteral("draft");
            changed = true;
        }
    }
    if (!changed) {
        setError(QStringLiteral("当前剧集没有待采纳的结构建议。"));
        return false;
    }
    invalidateConfirmation(episode);
    clearError();
    markDraftChanged();
    emit episodeChanged();
    return true;
}

bool ProjectController::setProjectContentConfirmed(bool confirmed)
{
    if (!hasOpenProject()) {
        setError(QStringLiteral("请先打开作品。"));
        return false;
    }
    if (confirmed) {
        const bool hasUnacceptedTemplate = std::any_of(
            m_draft.episodes.cbegin(), m_draft.episodes.cend(),
            [](const EpisodeDraft& episode) {
                if (episode.contentStatus == QStringLiteral("suggestion")) {
                    return true;
                }
                return std::any_of(episode.scenes.cbegin(), episode.scenes.cend(),
                                   [](const SceneDraft& scene) {
                                       return scene.contentStatus
                                              == QStringLiteral("suggestion");
                                   });
            });
        if (hasUnacceptedTemplate) {
            setError(QStringLiteral("作品中仍有未采纳的模板建议，请先在对应剧集中采纳或移除。"));
            return false;
        }
    }
    const QString status = confirmed ? QStringLiteral("confirmed")
                                     : QStringLiteral("draft");
    if (m_draft.contentStatus == status) {
        return true;
    }
    m_draft.contentStatus = status;
    clearError();
    markDraftChanged();
    emit projectChanged();
    return true;
}

bool ProjectController::setEpisodeContentConfirmed(bool confirmed)
{
    EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        setError(QStringLiteral("请先打开作品并选择剧集。"));
        return false;
    }
    if (confirmed
        && (episode->contentStatus == QStringLiteral("suggestion")
            || std::any_of(episode->scenes.cbegin(), episode->scenes.cend(),
                           [](const SceneDraft& scene) {
                               return scene.contentStatus == QStringLiteral("suggestion");
                           }))) {
        setError(QStringLiteral("请先采纳或移除本集的模板建议，再确认本集内容。"));
        return false;
    }
    const QString status = confirmed ? QStringLiteral("confirmed")
                                    : QStringLiteral("draft");
    if (episode->contentStatus == status) {
        return true;
    }
    episode->contentStatus = status;
    clearError();
    markDraftChanged();
    emit episodeChanged();
    return true;
}

bool ProjectController::updateEpisodeField(const QString& field, const QString& value)
{
    EpisodeDraft* episode = selectedEpisode();
    if (episode == nullptr) {
        setError(QStringLiteral("请先打开作品并选择剧集。"));
        return false;
    }
    QString* target = nullptr;
    if (field == QStringLiteral("description")) {
        target = &episode->brief.description;
    } else if (field == QStringLiteral("storySynopsis")) {
        target = &episode->brief.storySynopsis;
    } else if (field == QStringLiteral("genre")) {
        target = &episode->brief.genre;
    } else if (field == QStringLiteral("theme")) {
        target = &episode->brief.theme;
    } else if (field == QStringLiteral("centralConflict")) {
        target = &episode->brief.centralConflict;
    } else if (field == QStringLiteral("characterRelationships")) {
        target = &episode->brief.characterRelationships;
    } else if (field == QStringLiteral("endingDirection")) {
        target = &episode->brief.endingDirection;
    } else if (field == QStringLiteral("episodeOutline")) {
        target = &episode->brief.episodeOutline;
    } else if (field == QStringLiteral("sceneOutline")) {
        target = &episode->brief.sceneOutline;
    } else if (field == QStringLiteral("targetAudience")) {
        target = &episode->brief.targetAudience;
    } else if (field == QStringLiteral("tone")) {
        target = &episode->brief.tone;
    } else if (field == QStringLiteral("targetDuration")) {
        target = &episode->brief.targetDuration;
    } else if (field == QStringLiteral("language")) {
        target = &episode->brief.language;
    } else if (field == QStringLiteral("platformDirection")) {
        target = &episode->brief.platformDirection;
    } else if (field == QStringLiteral("requiredElements")) {
        target = &episode->brief.requiredElements;
    } else if (field == QStringLiteral("forbiddenElements")) {
        target = &episode->brief.forbiddenElements;
    } else {
        setError(QStringLiteral("无法识别要保存的剧集字段。"));
        return false;
    }
    const QString normalizedValue = value.isNull() ? QStringLiteral("") : value;
    if (*target == normalizedValue) {
        return true;
    }
    *target = normalizedValue;
    invalidateConfirmation(episode);
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::updateDraftField(const QString& field, const QString& value)
{
    if (!hasOpenProject()) {
        setError(QStringLiteral("请先打开作品，再编辑内容。"));
        return false;
    }

    const QString normalizedValue = value.isNull() ? QStringLiteral("") : value;
    if (field == QStringLiteral("scriptText")) {
        EpisodeDraft* episode = selectedEpisode();
        if (episode == nullptr) {
            setError(QStringLiteral("请先选择剧集，再编辑剧本正文。"));
            return false;
        }
        if (!scriptTextEditable()) {
            setError(QStringLiteral("结构化剧本包含多个语义段落，请在对应段落中编辑。"));
            return false;
        }
        if (scriptText() == normalizedValue) {
            return true;
        }
        if (episode->scriptBlocks.isEmpty()) {
            ScriptBlockDraft block;
            block.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            episode->scriptBlocks.append(block);
        }
        episode->scriptBlocks.first().text = normalizedValue;
        episode->scriptText = normalizedValue;
        invalidateConfirmation(episode);
        clearError();
        markDraftChanged();
        return true;
    }

    QString* target = nullptr;
    if (field == QStringLiteral("description")) {
        target = &m_draft.brief.description;
    } else if (field == QStringLiteral("storySynopsis")) {
        target = &m_draft.brief.storySynopsis;
    } else if (field == QStringLiteral("genre")) {
        target = &m_draft.brief.genre;
    } else if (field == QStringLiteral("theme")) {
        target = &m_draft.brief.theme;
    } else if (field == QStringLiteral("centralConflict")) {
        target = &m_draft.brief.centralConflict;
    } else if (field == QStringLiteral("characterRelationships")) {
        target = &m_draft.brief.characterRelationships;
    } else if (field == QStringLiteral("endingDirection")) {
        target = &m_draft.brief.endingDirection;
    } else if (field == QStringLiteral("episodeOutline")) {
        target = &m_draft.brief.episodeOutline;
    } else if (field == QStringLiteral("sceneOutline")) {
        target = &m_draft.brief.sceneOutline;
    } else if (field == QStringLiteral("targetAudience")) {
        target = &m_draft.brief.targetAudience;
    } else if (field == QStringLiteral("tone")) {
        target = &m_draft.brief.tone;
    } else if (field == QStringLiteral("targetDuration")) {
        target = &m_draft.brief.targetDuration;
    } else if (field == QStringLiteral("language")) {
        target = &m_draft.brief.language;
    } else if (field == QStringLiteral("platformDirection")) {
        target = &m_draft.brief.platformDirection;
    } else if (field == QStringLiteral("requiredElements")) {
        target = &m_draft.brief.requiredElements;
    } else if (field == QStringLiteral("forbiddenElements")) {
        target = &m_draft.brief.forbiddenElements;
    } else {
        setError(QStringLiteral("无法识别要保存的作品字段。"));
        return false;
    }

    if (*target == normalizedValue) {
        return true;
    }
    *target = normalizedValue;
    invalidateConfirmation(field == QStringLiteral("scriptText") ? selectedEpisode() : nullptr);
    clearError();
    markDraftChanged();
    return true;
}

void ProjectController::retrySave()
{
    if (!hasOpenProject() || (m_saveState != SaveState::Failed
                              && m_saveState != SaveState::Unsaved)) {
        return;
    }
    clearError();
    setSaveState(SaveState::Unsaved);
    m_autosaveTimer.start(100);
}

void ProjectController::clearError()
{
    if (m_errorMessage.isEmpty()) {
        return;
    }
    m_errorMessage.clear();
    emit errorMessageChanged();
}

void ProjectController::markUnsaved()
{
    if (hasOpenProject()) {
        setSaveState(SaveState::Unsaved);
        m_autosaveTimer.start();
    }
}

void ProjectController::markSaving()
{
    if (hasOpenProject()) {
        setSaveState(SaveState::Saving);
    }
}

void ProjectController::markSaved()
{
    if (hasOpenProject()) {
        m_autosaveTimer.stop();
        setSaveState(SaveState::Saved);
        clearError();
        emit projectChanged();
    }
}

void ProjectController::markSaveFailed(const QString& message)
{
    if (!hasOpenProject()) {
        return;
    }
    m_autosaveTimer.stop();
    setSaveState(SaveState::Failed);
    setError(message.isEmpty() ? QStringLiteral("保存失败，修改仍未保存。") : message);
}

void ProjectController::setError(const QString& message)
{
    if (m_errorMessage == message) {
        return;
    }
    m_errorMessage = message;
    emit errorMessageChanged();
}

void ProjectController::setOperationMessage(const QString& message)
{
    if (m_operationMessage == message) {
        return;
    }
    m_operationMessage = message;
    emit operationMessageChanged();
}

void ProjectController::setSaveState(SaveState state)
{
    if (m_saveState == state) {
        return;
    }
    m_saveState = state;
    emit saveStatusChanged();
}

void ProjectController::saveDraftNow()
{
    if (!hasOpenProject() || (m_saveState != SaveState::Unsaved
                              && m_saveState != SaveState::Failed)) {
        return;
    }

    markSaving();
    QString error;
    if (!m_repository.saveDraft(m_draft, &error)) {
        markSaveFailed(error);
        return;
    }

    markSaved();
    refreshHistory();
    refreshStoryImpacts();
}

bool ProjectController::persistDraftImmediately(QString* errorMessage)
{
    if (!hasOpenProject()) {
        const QString message = QStringLiteral("没有已打开的作品，无法保存 AI 任务。");
        setError(message);
        if (errorMessage != nullptr) {
            *errorMessage = message;
        }
        return false;
    }
    m_autosaveTimer.stop();
    markSaving();
    QString error;
    if (!m_repository.saveDraft(m_draft, &error)) {
        markSaveFailed(error);
        if (errorMessage != nullptr) {
            *errorMessage = error;
        }
        return false;
    }
    markSaved();
    refreshHistory();
    refreshStoryImpacts();
    if (errorMessage != nullptr) {
        errorMessage->clear();
    }
    return true;
}

EpisodeDraft* ProjectController::selectedEpisode()
{
    const auto found = std::find_if(m_draft.episodes.begin(), m_draft.episodes.end(),
                                    [this](const EpisodeDraft& episode) {
                                        return episode.id == m_selectedEpisodeId;
                                    });
    return found == m_draft.episodes.end() ? nullptr : &*found;
}

const EpisodeDraft* ProjectController::selectedEpisode() const
{
    const auto found = std::find_if(m_draft.episodes.cbegin(), m_draft.episodes.cend(),
                                    [this](const EpisodeDraft& episode) {
                                        return episode.id == m_selectedEpisodeId;
                                    });
    return found == m_draft.episodes.cend() ? nullptr : &*found;
}

void ProjectController::markDraftChanged()
{
    ++m_structureRevision;
    if (!m_qualityReport.isEmpty()) {
        m_qualityReport.clear();
        emit qualityReportChanged();
    }
    emit draftChanged();
    emit aiGenerationTasksChanged();
    setSaveState(SaveState::Unsaved);
    m_autosaveTimer.start();
}

AiGenerationTaskDraft* ProjectController::findAiTask(const QString& taskId)
{
    const auto found = std::find_if(m_draft.aiGenerationTasks.begin(),
                                    m_draft.aiGenerationTasks.end(),
                                    [&taskId](const AiGenerationTaskDraft& task) {
                                        return task.id == taskId;
                                    });
    return found == m_draft.aiGenerationTasks.end() ? nullptr : &*found;
}

const AiGenerationTaskDraft* ProjectController::findAiTask(const QString& taskId) const
{
    const auto found = std::find_if(m_draft.aiGenerationTasks.cbegin(),
                                    m_draft.aiGenerationTasks.cend(),
                                    [&taskId](const AiGenerationTaskDraft& task) {
                                        return task.id == taskId;
                                    });
    return found == m_draft.aiGenerationTasks.cend() ? nullptr : &*found;
}

void ProjectController::refreshHistory()
{
    if (!hasOpenProject()) {
        m_projectHistory.clear();
        m_episodeHistory.clear();
        m_storyboardVersions.clear();
        emit historyChanged();
        return;
    }
    QString error;
    m_projectHistory = m_repository.loadHistory(QStringLiteral("project"),
                                                currentProjectId(), &error);
    if (error.isEmpty() && !m_selectedEpisodeId.isEmpty()) {
        m_episodeHistory = m_repository.loadHistory(QStringLiteral("episode"),
                                                   m_selectedEpisodeId, &error);
        if (error.isEmpty()) {
            m_storyboardVersions = m_repository.loadHistory(QStringLiteral("storyboard_version"),
                                                             m_selectedEpisodeId, &error);
        }
    } else {
        m_episodeHistory.clear();
        m_storyboardVersions.clear();
    }
    if (!error.isEmpty()) {
        setError(error);
    }
    emit historyChanged();
}

void ProjectController::refreshStoryImpacts()
{
    if (!hasOpenProject()) {
        m_storyImpacts.clear();
        emit storyImpactsChanged();
        return;
    }
    QString error;
    m_storyImpacts = m_repository.loadStoryImpacts(&error);
    if (!error.isEmpty()) {
        setError(error);
        return;
    }
    emit storyImpactsChanged();
}

void ProjectController::invalidateConfirmation(EpisodeDraft* episode)
{
    if (m_draft.contentStatus == QStringLiteral("confirmed")) {
        m_draft.contentStatus = QStringLiteral("draft");
    }
    if (episode != nullptr && episode->contentStatus == QStringLiteral("confirmed")) {
        episode->contentStatus = QStringLiteral("draft");
    }
}

void ProjectController::invalidateBibleReferences(const QString& itemId)
{
    invalidateConfirmation();
    for (EpisodeDraft& episode : m_draft.episodes) {
        bool sceneReferenced = false;
        for (SceneDraft& scene : episode.scenes) {
            if (!scene.bibleItemIds.contains(itemId)) continue;
            scene.contentStatus = QStringLiteral("draft");
            sceneReferenced = true;
        }
        if (episode.bibleItemIds.contains(itemId) || sceneReferenced) {
            invalidateConfirmation(&episode);
        }
    }
}

} // 命名空间 sceneforge::project
