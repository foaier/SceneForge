#include "voiceauthorizationstore.h"
#include "projectrepository.h"
#include "trustprovenance.h"
#include "audioformatmigration.h"
#include "voiceselectionmigration.h"
#include "dialoguemixmigration.h"
#include "storyimpactlocations.h"
#include "visualasset.h"
#include "shotmediaasset.h"
#include "shotworkflow.h"
#include "qualityreviewstore.h"
#include "../ai/aivideotaskrecordcodec.h"
#include "../documents/documentimportstore.h"

#include "biblecatalog.h"
#include "scenebiblereferences.h"
#include "scenereferencestore.h"
#include "voiceprofilestore.h"
#include "dialoguelinestore.h"
#include "soundcuestore.h"
#include "subtitletrackstore.h"
#include "editsequencestore.h"
#include "editsequencecodec.h"
#include "editsequencehistorystore.h"
#include "scriptcatalog.h"
#include "storyimpactanalyzer.h"
#include "../platform/librarypathvalidator.h"
#include "../platform/directorywriteprobe.h"

#include <QDateTime>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QSqlError>
#include <QSqlQuery>
#include <QSet>
#include <QRegularExpression>
#include <QUuid>

#include <algorithm>

namespace sceneforge::project {
namespace {

using ai::AiVideoCandidateRecord;
using ai::AiVideoTaskMetadata;
using ai::AiVideoTaskRecordCodec;

void assignError(QString* destination, const QString& message);

QString shotWorkflowMigration()
{
    return QStringLiteral("ALTER TABLE shots ADD COLUMN workflow_status TEXT NOT NULL DEFAULT 'to_design' "
        "CHECK(workflow_status IN ('to_design','to_generate','to_review','confirmed','redo','archived'))");
}

QString shotDesignCandidatesMigration()
{
    return QStringLiteral("ALTER TABLE shots ADD COLUMN design_candidates_json TEXT NOT NULL DEFAULT '[]'");
}

QString createMediaAssetsTable()
{
    return QStringLiteral(
        "CREATE TABLE media_assets("
        "asset_id TEXT PRIMARY KEY, "
        "media_type TEXT NOT NULL CHECK(media_type IN ('video','audio','subtitle')), "
        "source_name TEXT NOT NULL, relative_path TEXT NOT NULL UNIQUE, format TEXT NOT NULL, "
        "sha256 TEXT NOT NULL, file_size INTEGER NOT NULL CHECK(file_size > 0), "
        "source_type TEXT NOT NULL CHECK(source_type IN ('imported','generated')), "
        "rights_status TEXT NOT NULL CHECK(rights_status IN "
        "('unknown','pending','authorized','restricted','unusable')), "
        "created_at TEXT NOT NULL)");
}

QString createShotMediaAssetsTable()
{
    return QStringLiteral(
        "CREATE TABLE shot_media_assets("
        "shot_id TEXT NOT NULL REFERENCES shots(shot_id) ON DELETE CASCADE, "
        "asset_id TEXT NOT NULL REFERENCES media_assets(asset_id) ON DELETE CASCADE, "
        "usage TEXT NOT NULL CHECK(usage IN "
        "('picture','video_reference','video_candidate','dialogue','narration','sound_effect','music',"
        "'ambience','audio_other','subtitle','subtitle_reference')), "
        "position INTEGER NOT NULL CHECK(position >= 0), "
        "PRIMARY KEY(shot_id, asset_id), UNIQUE(shot_id, position))");
}

bool validateAiVideoTaskRecords(const QList<AiGenerationTaskDraft>& tasks,
                                const QList<MediaAssetDraft>& assets,
                                const QList<EpisodeDraft>& episodes,
                                QString* errorMessage)
{
    QHash<QString, AiVideoTaskMetadata> metadataById;
    QHash<QString, const AiGenerationTaskDraft*> taskById;
    for (const AiGenerationTaskDraft& task : tasks) taskById.insert(task.id, &task);

    for (const AiGenerationTaskDraft& task : tasks) {
        if (task.operation != QStringLiteral("video_generate")) continue;
        const QJsonDocument manifest = QJsonDocument::fromJson(task.contextManifestJson.toUtf8());
        const QJsonValue videoTaskValue = manifest.object().value(QStringLiteral("videoTask"));
        AiVideoTaskMetadata metadata;
        QList<AiVideoCandidateRecord> candidates;
        QJsonParseError candidateParseError;
        const QJsonDocument candidateDocument = QJsonDocument::fromJson(
            task.candidateText.toUtf8(), &candidateParseError);
        if (!videoTaskValue.isObject()
            || !AiVideoTaskRecordCodec::decodeTaskMetadata(videoTaskValue.toObject(),
                    task.targetType, task.targetId, &metadata, errorMessage)
            || candidateParseError.error != QJsonParseError::NoError
            || !candidateDocument.isArray()
            || !AiVideoTaskRecordCodec::decodeCandidates(candidateDocument.array(),
                                                         &candidates, errorMessage)
            || (metadata.kind == QStringLiteral("batch") && !candidates.isEmpty())) {
            if (errorMessage != nullptr && errorMessage->isEmpty()) {
                *errorMessage = QStringLiteral("视频任务或候选快照无效，作品数据已保留。");
            }
            return false;
        }
        if ((metadata.kind == QStringLiteral("batch")
             && task.status != QStringLiteral("awaiting_confirmation")
             && task.status != QStringLiteral("queued")
             && task.status != QStringLiteral("running")
             && task.status != QStringLiteral("partial_success")
             && task.status != QStringLiteral("succeeded")
             && task.status != QStringLiteral("failed")
             && task.status != QStringLiteral("cancelled")
             && task.status != QStringLiteral("interrupted"))
            || (metadata.kind != QStringLiteral("batch")
                && (task.targetType != QStringLiteral("shot")
                    || (task.status != QStringLiteral("awaiting_confirmation")
                        && task.status != QStringLiteral("queued")
                        && task.status != QStringLiteral("running")
                        && task.status != QStringLiteral("succeeded")
                        && task.status != QStringLiteral("failed")
                        && task.status != QStringLiteral("cancelled")
                        && task.status != QStringLiteral("interrupted")
                        && task.status != QStringLiteral("accepted")
                        && task.status != QStringLiteral("rejected"))))) {
            assignError(errorMessage, QStringLiteral("视频任务状态与单项或批次任务类型不匹配。"));
            return false;
        }
        const bool targetExists = metadata.kind == QStringLiteral("batch")
            ? std::any_of(episodes.cbegin(), episodes.cend(), [&task](const EpisodeDraft& episode) {
                  return episode.id == task.targetId;
              })
            : std::any_of(episodes.cbegin(), episodes.cend(), [&task](const EpisodeDraft& episode) {
                  return std::any_of(episode.shots.cbegin(), episode.shots.cend(),
                      [&task](const ShotDraft& shot) { return shot.id == task.targetId; });
              });
        if (!targetExists) {
            assignError(errorMessage, QStringLiteral("视频任务目标已不存在，作品数据已保留。"));
            return false;
        }

        for (const AiVideoCandidateRecord& candidate : candidates) {
            const auto asset = std::find_if(assets.cbegin(), assets.cend(),
                [&candidate](const MediaAssetDraft& item) {
                    return item.id == candidate.mediaAssetId;
                });
            const bool linkedToTarget = std::any_of(episodes.cbegin(), episodes.cend(),
                [&task, &candidate](const EpisodeDraft& episode) {
                    return std::any_of(episode.shots.cbegin(), episode.shots.cend(),
                        [&task, &candidate](const ShotDraft& shot) {
                            return shot.id == task.targetId
                                && std::any_of(shot.mediaAssets.cbegin(), shot.mediaAssets.cend(),
                                    [&candidate](const ShotMediaLinkDraft& link) {
                                        return link.assetId == candidate.mediaAssetId
                                            && link.usage == QStringLiteral("video_candidate");
                                    });
                        });
                });
            if (asset == assets.cend() || asset->mediaType != QStringLiteral("video")
                || asset->sourceType != QStringLiteral("generated") || !linkedToTarget) {
                assignError(errorMessage,
                            QStringLiteral("视频候选必须关联同一镜头的生成视频素材，作品数据已保留。"));
                return false;
            }
        }
        metadataById.insert(task.id, metadata);
    }

    for (auto it = metadataById.cbegin(); it != metadataById.cend(); ++it) {
        const AiVideoTaskMetadata& metadata = it.value();
        const AiGenerationTaskDraft* task = taskById.value(it.key(), nullptr);
        if (task == nullptr) {
            assignError(errorMessage, QStringLiteral("视频任务身份索引无效。"));
            return false;
        }
        if (metadata.kind != QStringLiteral("batch")) {
            if (metadata.kind == QStringLiteral("shot")) {
                const AiGenerationTaskDraft* parent = taskById.value(metadata.parentTaskId, nullptr);
                const auto parentMetadata = metadataById.constFind(metadata.parentTaskId);
                if (parent == nullptr || parentMetadata == metadataById.cend()
                    || parentMetadata->kind != QStringLiteral("batch")
                    || parentMetadata->batchId != metadata.batchId) {
                    assignError(errorMessage, QStringLiteral("视频子任务引用的批次不存在或不匹配。"));
                    return false;
                }
                const bool shotInEpisode = std::any_of(episodes.cbegin(), episodes.cend(),
                    [&task, parent](const EpisodeDraft& episode) {
                        return episode.id == parent->targetId
                            && std::any_of(episode.shots.cbegin(), episode.shots.cend(),
                                [&task](const ShotDraft& shot) { return shot.id == task->targetId; });
                    });
                if (!shotInEpisode) {
                    assignError(errorMessage, QStringLiteral("视频子任务镜头不属于其批次剧集。"));
                    return false;
                }
            }
            continue;
        }

        QSet<QString> childShotIds;
        for (const QString& childId : metadata.childTaskIds) {
            const AiGenerationTaskDraft* child = taskById.value(childId, nullptr);
            const auto childMetadata = metadataById.constFind(childId);
            if (child == nullptr || childMetadata == metadataById.cend()
                || childMetadata->kind != QStringLiteral("shot")
                || childMetadata->parentTaskId != task->id
                || childMetadata->batchId != metadata.batchId
                || childShotIds.contains(child->targetId)) {
                assignError(errorMessage, QStringLiteral("视频批次子任务缺失、重复或引用错误。"));
                return false;
            }
            childShotIds.insert(child->targetId);
        }
    }
    if (errorMessage) errorMessage->clear();
    return true;
}

void assignError(QString* destination, const QString& message)
{
    if (destination != nullptr) {
        *destination = message;
    }
}

QString databaseFailure(const QString& action, const QSqlError& error)
{
    return action + QStringLiteral("：") + error.text();
}

std::unique_ptr<QLockFile> lockProjectAccess(const QString& projectPath, QString* error)
{
    QString identity = QDir::cleanPath(projectPath);
#ifdef Q_OS_WIN
    identity = identity.toCaseFolded();
#endif
    const auto key = QString::fromLatin1(QCryptographicHash::hash(identity.toUtf8(), QCryptographicHash::Sha256).toHex());
    auto guard = std::make_unique<QLockFile>(QFileInfo(projectPath).dir().filePath(
        QStringLiteral(".sceneforge-access-") + key + QStringLiteral(".lock")));
    guard->setStaleLockTime(0);
    if (!guard->tryLock(0)) {
        assignError(error, guard->error() == QLockFile::PermissionError
            ? QStringLiteral("无法锁定作品访问，请检查资料库目录的写入权限。")
            : QStringLiteral("作品正在其他进程中打开或移除，请等待完成后再试。"));
        return {};
    }
    return guard;
}

bool isAiTaskStatus(const QString& status)
{
    static const QSet<QString> statuses{
        QStringLiteral("awaiting_confirmation"), QStringLiteral("queued"),
        QStringLiteral("running"), QStringLiteral("partial_success"),
        QStringLiteral("succeeded"), QStringLiteral("failed"),
        QStringLiteral("cancelled"), QStringLiteral("interrupted"),
        QStringLiteral("accepted"), QStringLiteral("rejected")};
    return statuses.contains(status);
}

bool isAiTaskOperation(const QString& operation)
{
    static const QSet<QString> operations{
        QStringLiteral("story_development"), QStringLiteral("bible_suggest"),
        QStringLiteral("bible_update_suggest"),
        QStringLiteral("script_generate"),
        QStringLiteral("script_continue"), QStringLiteral("script_rewrite"),
        QStringLiteral("script_compress"), QStringLiteral("script_expand"),
        QStringLiteral("script_polish"), QStringLiteral("script_style_adjust"),
        QStringLiteral("script_analysis"), QStringLiteral("storyboard_generate"),
        QStringLiteral("image_generate"), QStringLiteral("video_generate")};
    return operations.contains(operation);
}

void closeConnection(QSqlDatabase* database, const QString& connectionName)
{
    database->close();
    *database = QSqlDatabase();
    QSqlDatabase::removeDatabase(connectionName);
}

bool readScalar(QSqlDatabase& database,
                const QString& statement,
                QVariant* value,
                QString* errorMessage)
{
    QSqlQuery query(database);
    if (!query.exec(statement) || !query.next()) {
        assignError(errorMessage,
                    databaseFailure(QStringLiteral("无法读取作品数据库信息"),
                                    query.lastError()));
        return false;
    }
    *value = query.value(0);
    return true;
}

QString projectDatabasePath(const QString& projectPath)
{
    return QDir(projectPath).filePath(QStringLiteral("project.sqlite"));
}

QString sqlString(const QString& value)
{
    QString escaped = value;
    escaped.replace(QLatin1Char('\''), QStringLiteral("''"));
    return QStringLiteral("'") + escaped + QLatin1Char('\'');
}

QJsonObject briefSnapshot(const CreativeBrief& brief)
{
    return {
        {QStringLiteral("description"), brief.description},
        {QStringLiteral("storySynopsis"), brief.storySynopsis},
        {QStringLiteral("genre"), brief.genre},
        {QStringLiteral("theme"), brief.theme},
        {QStringLiteral("centralConflict"), brief.centralConflict},
        {QStringLiteral("characterRelationships"), brief.characterRelationships},
        {QStringLiteral("endingDirection"), brief.endingDirection},
        {QStringLiteral("episodeOutline"), brief.episodeOutline},
        {QStringLiteral("sceneOutline"), brief.sceneOutline},
        {QStringLiteral("targetAudience"), brief.targetAudience},
        {QStringLiteral("tone"), brief.tone},
        {QStringLiteral("targetDuration"), brief.targetDuration},
        {QStringLiteral("language"), brief.language},
        {QStringLiteral("platformDirection"), brief.platformDirection},
        {QStringLiteral("requiredElements"), brief.requiredElements},
        {QStringLiteral("forbiddenElements"), brief.forbiddenElements}
    };
}

QString storyDevelopmentJson(const CreativeBrief& brief)
{
    const QJsonObject story{
        {QStringLiteral("storySynopsis"), brief.storySynopsis},
        {QStringLiteral("centralConflict"), brief.centralConflict},
        {QStringLiteral("characterRelationships"), brief.characterRelationships},
        {QStringLiteral("endingDirection"), brief.endingDirection},
        {QStringLiteral("episodeOutline"), brief.episodeOutline},
        {QStringLiteral("sceneOutline"), brief.sceneOutline}
    };
    return QString::fromUtf8(QJsonDocument(story).toJson(QJsonDocument::Compact));
}

bool readStoryDevelopment(const QString& json, CreativeBrief* brief)
{
    const QJsonDocument document = QJsonDocument::fromJson(json.toUtf8());
    if (!document.isObject()) {
        return false;
    }
    const QJsonObject story = document.object();
    brief->storySynopsis = story.value(QStringLiteral("storySynopsis")).toString();
    brief->centralConflict = story.value(QStringLiteral("centralConflict")).toString();
    brief->characterRelationships = story.value(QStringLiteral("characterRelationships")).toString();
    brief->endingDirection = story.value(QStringLiteral("endingDirection")).toString();
    brief->episodeOutline = story.value(QStringLiteral("episodeOutline")).toString();
    brief->sceneOutline = story.value(QStringLiteral("sceneOutline")).toString();
    return true;
}

QString composeScriptText(const QList<ScriptBlockDraft>& blocks)
{
    QStringList textParts;
    for (const ScriptBlockDraft& block : blocks) {
        textParts.append(block.text);
    }
    const auto text = textParts.join(QLatin1Char('\n'));
    return text.isNull() ? QStringLiteral("") : text;
}

QJsonObject scriptBlockSnapshot(const ScriptBlockDraft& block)
{
    return {
        {QStringLiteral("id"), block.id},
        {QStringLiteral("sceneId"), block.sceneId},
        {QStringLiteral("blockType"), block.blockType},
        {QStringLiteral("text"), block.text},
        {QStringLiteral("contentStatus"), block.contentStatus},
        {QStringLiteral("sortOrder"), block.sortOrder}
    };
}

QJsonObject sceneSnapshot(const SceneDraft& scene)
{
    auto ids = scene.bibleItemIds;
    std::sort(ids.begin(), ids.end());
    return {
        {QStringLiteral("id"), scene.id},
        {QStringLiteral("title"), scene.title},
        {QStringLiteral("goal"), scene.goal},
        {QStringLiteral("conflictOrTurn"), scene.conflictOrTurn},
        {QStringLiteral("targetDurationSeconds"), scene.targetDurationSeconds},
        {QStringLiteral("breakdown"), sceneBreakdownToJson(scene.breakdown)},
        {QStringLiteral("bibleItemIds"), QJsonArray::fromStringList(ids)},
        {QStringLiteral("sortOrder"), scene.sortOrder},
        {QStringLiteral("contentStatus"), scene.contentStatus}
    };
}

QJsonObject shotSnapshot(const ShotDraft& shot)
{
    QJsonArray scriptBlockIds;
    QJsonArray bibleItemIds;
    QJsonArray mediaAssets;
    for (const QString& id : shot.scriptBlockIds) {
        scriptBlockIds.append(id);
    }
    for (const QString& id : shot.bibleItemIds) {
        bibleItemIds.append(id);
    }
    for (const ShotMediaLinkDraft& link : shot.mediaAssets) {
        mediaAssets.append(QJsonObject{
            {QStringLiteral("assetId"), link.assetId},
            {QStringLiteral("usage"), link.usage},
            {QStringLiteral("sortOrder"), link.sortOrder}
        });
    }
    return {
        {QStringLiteral("id"), shot.id},
        {QStringLiteral("sceneId"), shot.sceneId},
        {QStringLiteral("sortOrder"), shot.sortOrder},
        {QStringLiteral("title"), shot.title},
        {QStringLiteral("description"), shot.description},
        {QStringLiteral("design"), shotDesignToJson(shot.design)},
        {QStringLiteral("contentStatus"), shot.contentStatus},
        {QStringLiteral("workflowStatus"), shot.workflowStatus},
        {QStringLiteral("scriptBlockIds"), scriptBlockIds},
        {QStringLiteral("bibleItemIds"), bibleItemIds},
        {QStringLiteral("mediaAssets"), mediaAssets},
        {QStringLiteral("designCandidates"), shotDesignCandidatesToJson(shot.designCandidates)}
    };
}

QJsonObject mediaAssetSnapshot(const MediaAssetDraft& asset)
{
    return {
        {QStringLiteral("id"), asset.id},
        {QStringLiteral("mediaType"), asset.mediaType},
        {QStringLiteral("sourceName"), asset.sourceName},
        {QStringLiteral("relativePath"), asset.relativePath},
        {QStringLiteral("format"), asset.format},
        {QStringLiteral("sha256"), asset.sha256},
        {QStringLiteral("fileSize"), asset.fileSize},
        {QStringLiteral("sourceType"), asset.sourceType},
        {QStringLiteral("rightsStatus"), asset.rightsStatus},
        {QStringLiteral("createdAt"), asset.createdAt}
    };
}

QJsonObject visualReferenceSnapshot(const VisualReferenceDraft& reference)
{
    QJsonArray shotIds;
    QJsonArray bibleItemIds;
    for (const QString& id : reference.shotIds) {
        shotIds.append(id);
    }
    for (const QString& id : reference.bibleItemIds) {
        bibleItemIds.append(id);
    }
    return {
        {QStringLiteral("id"), reference.id},
        {QStringLiteral("title"), reference.title},
        {QStringLiteral("description"), reference.description},
        {QStringLiteral("usage"), reference.usage},
        {QStringLiteral("assets"), QJsonArray::fromVariantList(reference.assets)},
        {QStringLiteral("sceneId"), reference.sceneId},
        {QStringLiteral("shotIds"), shotIds},
        {QStringLiteral("bibleItemIds"), bibleItemIds}
    };
}

QString scriptBlocksJson(const QList<ScriptBlockDraft>& blocks)
{
    QJsonArray array;
    for (const ScriptBlockDraft& block : blocks) {
        array.append(scriptBlockSnapshot(block));
    }
    return QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact));
}

bool readScriptBlocks(const QString& json,
                      QList<ScriptBlockDraft>* blocks,
                      const QSet<QString>& sceneIds)
{
    const QJsonDocument document = QJsonDocument::fromJson(json.toUtf8());
    if (!document.isArray()) {
        return false;
    }
    QSet<QString> ids;
    QSet<int> positions;
    for (const QJsonValue& value : document.array()) {
        if (!value.isObject()) {
            return false;
        }
        const QJsonObject object = value.toObject();
        ScriptBlockDraft block;
        block.id = object.value(QStringLiteral("id")).toString();
        block.sceneId = object.value(QStringLiteral("sceneId")).toString();
        block.blockType = object.value(QStringLiteral("blockType")).toString();
        block.text = object.value(QStringLiteral("text")).toString();
        block.contentStatus = object.value(QStringLiteral("contentStatus")).toString();
        block.sortOrder = object.value(QStringLiteral("sortOrder")).toInt(-1);
        if (QUuid::fromString(block.id).isNull() || ids.contains(block.id)
            || !scriptcatalog::isBlockType(block.blockType)
            || block.sortOrder < 0 || positions.contains(block.sortOrder)
            || (!block.sceneId.isEmpty() && !sceneIds.isEmpty()
                && !sceneIds.contains(block.sceneId))
            || (block.contentStatus != QStringLiteral("draft")
                && block.contentStatus != QStringLiteral("confirmed")
                && block.contentStatus != QStringLiteral("suggestion"))) {
            return false;
        }
        ids.insert(block.id);
        positions.insert(block.sortOrder);
        blocks->append(block);
    }
    return !blocks->isEmpty();
}

QJsonObject scriptVersionSnapshot(const ScriptVersionDraft& version)
{
    return {
        {QStringLiteral("id"), version.id},
        {QStringLiteral("language"), version.language},
        {QStringLiteral("versionType"), version.versionType},
        {QStringLiteral("contentStatus"), version.contentStatus},
        {QStringLiteral("sourceVersionId"), version.sourceVersionId},
        {QStringLiteral("blocks"), QJsonDocument::fromJson(
             scriptBlocksJson(version.blocks).toUtf8()).array()}
    };
}

QJsonObject episodeSnapshot(const EpisodeDraft& episode)
{
    QJsonArray scenes;
    QJsonArray scriptBlocks;
    QJsonArray shots;
    QJsonArray visualReferences;
    QJsonArray bibleItemIds;
    QStringList sortedBibleItemIds = episode.bibleItemIds;
    std::sort(sortedBibleItemIds.begin(), sortedBibleItemIds.end());
    for (const SceneDraft& scene : episode.scenes) {
        scenes.append(sceneSnapshot(scene));
    }
    for (const ScriptBlockDraft& block : episode.scriptBlocks) {
        scriptBlocks.append(scriptBlockSnapshot(block));
    }
    for (const ShotDraft& shot : episode.shots) {
        shots.append(shotSnapshot(shot));
    }
    for (const VisualReferenceDraft& reference : episode.visualReferences) {
        visualReferences.append(visualReferenceSnapshot(reference));
    }
    for (const QString& itemId : sortedBibleItemIds) {
        bibleItemIds.append(itemId);
    }
    return {
        {QStringLiteral("id"), episode.id},
        {QStringLiteral("title"), episode.title},
        {QStringLiteral("sortOrder"), episode.sortOrder},
        {QStringLiteral("contentStatus"), episode.contentStatus},
        {QStringLiteral("brief"), briefSnapshot(episode.brief)},
        {QStringLiteral("scriptText"), episode.scriptText},
        {QStringLiteral("scenes"), scenes},
        {QStringLiteral("scriptBlocks"), scriptBlocks},
        {QStringLiteral("shots"), shots},
        {QStringLiteral("visualReferences"), visualReferences},
        {QStringLiteral("bibleItemIds"), bibleItemIds}
    };
}

QJsonObject bibleItemSnapshot(const BibleItemDraft& item)
{
    QJsonArray references;
    for (const BibleItemDraft::Reference& reference : item.references) {
        references.append(QJsonObject{
            {QStringLiteral("source"), reference.source},
            {QStringLiteral("purpose"), reference.purpose}
        });
    }
    return {
        {QStringLiteral("id"), item.id},
        {QStringLiteral("itemType"), item.itemType},
        {QStringLiteral("name"), item.name},
        {QStringLiteral("description"), item.description},
        {QStringLiteral("contentStatus"), item.contentStatus},
        {QStringLiteral("certaintyStatus"), item.certaintyStatus},
        {QStringLiteral("details"), QJsonObject::fromVariantMap(item.details)},
        {QStringLiteral("references"), references}
    };
}

QJsonObject projectSnapshot(const ProjectDraft& project, QString* error = nullptr)
{
    QJsonArray episodes;
    QJsonArray bibleItems;
    QJsonArray mediaAssets;
    QJsonArray voiceProfiles;
    for (const auto& profile : project.voiceProfiles) voiceProfiles.append(QJsonObject::fromVariantMap(voiceProfileMap(profile)));
    QJsonArray voiceAuthorizations;
    for (const auto& record : project.voiceAuthorizations) voiceAuthorizations.append(QJsonObject::fromVariantMap(voiceAuthorizationMap(record)));
    QJsonArray editSequences;
    for (const auto& sequence : project.editSequences) {
        QByteArray encoded;
        if (!encodeEditSequence(sequence, &encoded, error)) return {};
        editSequences.append(QJsonDocument::fromJson(encoded).object());
    }
    QJsonArray subtitleTracks;
    for (const auto& track : project.subtitleTracks) subtitleTracks.append(QJsonObject::fromVariantMap(subtitleTrackMap(track)));
    QJsonArray soundCues;
    for (const auto& cue : project.soundCues) soundCues.append(QJsonObject::fromVariantMap(soundCueMap(cue)));
    QJsonArray dialogueLines;
    for (const auto& line : project.dialogueLines) dialogueLines.append(QJsonObject::fromVariantMap(dialogueLineMap(line)));
    QList<BibleItemDraft> sortedBibleItems = project.bibleItems;
    std::sort(sortedBibleItems.begin(), sortedBibleItems.end(),
              [](const BibleItemDraft& left,
                 const BibleItemDraft& right) { return left.id < right.id; });
    for (const BibleItemDraft& item : sortedBibleItems) {
        bibleItems.append(bibleItemSnapshot(item));
    }
    for (const MediaAssetDraft& asset : project.mediaAssets) {
        mediaAssets.append(mediaAssetSnapshot(asset));
    }
    for (const EpisodeDraft& episode : project.episodes) {
        QJsonArray bibleItemIds;
        QStringList sortedBibleItemIds = episode.bibleItemIds;
        std::sort(sortedBibleItemIds.begin(), sortedBibleItemIds.end());
        for (const QString& itemId : sortedBibleItemIds) {
            bibleItemIds.append(itemId);
        }
        episodes.append(QJsonObject{
            {QStringLiteral("id"), episode.id},
            {QStringLiteral("title"), episode.title},
            {QStringLiteral("sortOrder"), episode.sortOrder},
            {QStringLiteral("contentStatus"), episode.contentStatus},
            {QStringLiteral("bibleItemIds"), bibleItemIds}
        });
    }
    return {
        {QStringLiteral("brief"), briefSnapshot(project.brief)},
        {QStringLiteral("contentStatus"), project.contentStatus},
        {QStringLiteral("bibleItems"), bibleItems},
        {QStringLiteral("voiceProfiles"), voiceProfiles},
        {QStringLiteral("dialogueLines"), dialogueLines},
        {QStringLiteral("soundCues"), soundCues},
        {QStringLiteral("subtitleTracks"), subtitleTracks},
        {QStringLiteral("editSequences"), editSequences},
        {QStringLiteral("voiceAuthorizations"), voiceAuthorizations},
        {QStringLiteral("mediaAssets"), mediaAssets},
        {QStringLiteral("episodes"), episodes}
    };
}

QString jsonText(const QJsonObject& value)
{
    return QString::fromUtf8(QJsonDocument(value).toJson(QJsonDocument::Compact));
}

} // 命名空间

ProjectRepository::~ProjectRepository()
{
    closeProject();
}

bool ProjectRepository::setLibraryRoot(const QString& path, QString* errorMessage)
{
    if (path.trimmed().isEmpty()) {
        assignError(errorMessage, QStringLiteral("请选择作品资料库目录。"));
        return false;
    }
    QString validationError;
    const QString cleanedPath = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    if (!platform::validateLibraryPath(cleanedPath, &validationError)) {
        assignError(errorMessage, validationError);
        return false;
    }

    if (!QDir().mkpath(cleanedPath)) {
        assignError(errorMessage, QStringLiteral("无法创建作品资料库目录，请检查目录权限和可用空间。"));
        return false;
    }

    const QString canonicalPath = QFileInfo(cleanedPath).canonicalFilePath();
    if (canonicalPath.isEmpty()) {
        assignError(errorMessage, QStringLiteral("无法读取作品资料库目录。"));
        return false;
    }

    m_libraryRoot = QDir::cleanPath(canonicalPath);
    if (errorMessage != nullptr) {
        errorMessage->clear();
    }
    return true;
}

QString ProjectRepository::libraryRoot() const
{
    return m_libraryRoot;
}

QList<ProjectInfo> ProjectRepository::listProjects(QStringList* issues) const
{
    QList<ProjectInfo> projects;
    if (issues != nullptr) {
        issues->clear();
    }
    if (m_libraryRoot.isEmpty()) {
        return projects;
    }

    const QFileInfoList directories = QDir(m_libraryRoot).entryInfoList(
        QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks,
        QDir::Name | QDir::IgnoreCase);
    for (const QFileInfo& directory : directories) {
        if (directory.fileName() == QStringLiteral(".sceneforge-import-drafts")
            || directory.fileName().startsWith(QStringLiteral(".sceneforge-import-build-"))
            || directory.fileName().startsWith(QStringLiteral(".restore-"))
            || directory.fileName().endsWith(QStringLiteral(".sfpackage"), Qt::CaseInsensitive)
            || directory.fileName().contains(QStringLiteral(".sfpackage.partial-"), Qt::CaseInsensitive)) continue;
        const QString databasePath = projectDatabasePath(directory.absoluteFilePath());
        if (!QFileInfo(databasePath).isFile()) {
            if (issues != nullptr) {
                issues->append(QStringLiteral("目录中没有作品数据库：")
                               + directory.fileName());
            }
            continue;
        }

        const QString connectionName = QStringLiteral("project-list-")
                                       + QUuid::createUuid().toString(QUuid::WithoutBraces);
        ProjectInfo project;
        QString issue;
        {
            QSqlDatabase database = QSqlDatabase::addDatabase("QSQLITE", connectionName);
            database.setDatabaseName(databasePath);
            database.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
            if (!database.open()) {
                issue = databaseFailure(QStringLiteral("无法读取作品数据库"),
                                        database.lastError());
            } else if (!readProjectInfo(database, directory.absoluteFilePath(),
                                        &project, &issue)) {
                // 错误由元数据读取函数补充。
            }
            database.close();
        }
        QSqlDatabase::removeDatabase(connectionName);

        if (issue.isEmpty()) {
            projects.append(project);
        } else if (issues != nullptr) {
            issues->append(directory.fileName() + QStringLiteral("：") + issue);
        }
    }

    return projects;
}

bool ProjectRepository::createProject(const QString& name,
                                      const QString& initialDescription,
                                      const QString& projectType,
                                      ProjectInfo* project,
                                      QString* errorMessage,
                                      const QString& requestedId)
{
    if (hasOpenProject()) {
        assignError(errorMessage, QStringLiteral("请先关闭当前作品，再创建新作品。"));
        return false;
    }
    if (m_libraryRoot.isEmpty()) {
        assignError(errorMessage, QStringLiteral("请先设置作品资料库目录。"));
        return false;
    }

    const QString projectName = name.trimmed();
    if (projectName.isEmpty()) {
        assignError(errorMessage, QStringLiteral("请输入作品名称。"));
        return false;
    }
    if (projectType != QStringLiteral("single_short")
        && projectType != QStringLiteral("series")) {
        assignError(errorMessage, QStringLiteral("作品类型无效，请选择单集短片或多集短剧。"));
        return false;
    }

    ProjectInfo newProject;
    if (!requestedId.isEmpty() && (QUuid::fromString(requestedId).isNull()
        || QUuid::fromString(requestedId).toString(QUuid::WithoutBraces) != requestedId)) {
        assignError(errorMessage, QStringLiteral("新作品身份无效。"));
        return false;
    }
    newProject.id = requestedId.isEmpty() ? QUuid::createUuid().toString(QUuid::WithoutBraces) : requestedId;
    newProject.name = projectName;
    newProject.projectType = projectType;
    newProject.path = QDir(m_libraryRoot).filePath(newProject.id);
    newProject.lastSavedAt = QDateTime::currentDateTimeUtc();
    if (QFileInfo::exists(newProject.path)) {
        assignError(errorMessage, QStringLiteral("作品目录已存在，请重试。"));
        return false;
    }

    const QStringList requiredDirectories = {
        QStringLiteral("media/originals"),
        QStringLiteral("media/generated"),
        QStringLiteral("media/derived"),
        QStringLiteral("thumbnails"),
        QStringLiteral("exports"),
        QStringLiteral("temp")
    };
    for (const QString& relativePath : requiredDirectories) {
        if (!QDir().mkpath(QDir(newProject.path).filePath(relativePath))) {
            assignError(errorMessage,
                        QStringLiteral("无法创建作品目录，请检查资料库权限和剩余空间。"));
            return false;
        }
    }

    auto projectLock = std::make_unique<QLockFile>(
        QDir(newProject.path).filePath(QStringLiteral(".sceneforge.lock")));
    if (!projectLock->tryLock(0)) {
        assignError(errorMessage, QStringLiteral("无法锁定新作品目录，请检查权限或关闭占用它的进程。"));
        return false;
    }

    const QString connectionName = QStringLiteral("project-") + newProject.id;
    QSqlDatabase database;
    if (!openConnection(projectDatabasePath(newProject.path), connectionName,
                        &database, errorMessage)) {
        return false;
    }
    ProjectDraft initialDraft;
    initialDraft.brief.description = initialDescription.isNull()
                                        ? QStringLiteral("")
                                        : initialDescription;
    if (!initializeProjectDatabase(database, newProject, initialDraft, errorMessage)) {
        closeConnection(&database, connectionName);
        return false;
    }

    m_connectionName = connectionName;
    m_database = database;
    m_projectLock = std::move(projectLock);
    m_currentProject = newProject;
    if (project != nullptr) {
        *project = newProject;
    }
    if (errorMessage != nullptr) {
        errorMessage->clear();
    }
    return true;
}

bool ProjectRepository::openProject(const QString& projectPath,
                                    ProjectInfo* project,
                                    QString* errorMessage)
{
    if (hasOpenProject()) {
        assignError(errorMessage, QStringLiteral("请先关闭当前作品，再打开其他作品。"));
        return false;
    }
    if (!isDirectChildOfLibrary(projectPath)) {
        assignError(errorMessage, QStringLiteral("作品必须位于当前资料库的直属目录中。"));
        return false;
    }

    const QString canonicalProjectPath = QFileInfo(projectPath).canonicalFilePath();
    // 锁放在资料库中，移除时释放作品内锁后仍能阻止另一个实例打开目录。
    const auto accessGuard = lockProjectAccess(canonicalProjectPath, errorMessage);
    if (!accessGuard) return false;
    const QString databasePath = projectDatabasePath(canonicalProjectPath);
    if (!QFileInfo(databasePath).isFile()) {
        assignError(errorMessage, QStringLiteral("所选目录中没有可打开的作品数据库。"));
        return false;
    }

    auto projectLock = std::make_unique<QLockFile>(
        QDir(canonicalProjectPath).filePath(QStringLiteral(".sceneforge.lock")));
    if (!projectLock->tryLock(0)) {
        assignError(errorMessage,
                    projectLock->error() == QLockFile::PermissionError
                        ? QStringLiteral("作品目录不可写，无法打开作品；请检查目录权限。")
                        : QStringLiteral("作品正在其他进程中打开，首阶段不支持同时写入同一作品。"));
        return false;
    }

    const QString connectionName = QStringLiteral("project-")
                                   + QUuid::createUuid().toString(QUuid::WithoutBraces);
    QSqlDatabase database;
    if (!openConnection(databasePath, connectionName, &database, errorMessage)) {
        return false;
    }
    if (!migrateProjectDatabase(database, canonicalProjectPath, errorMessage)) {
        closeConnection(&database, connectionName);
        return false;
    }

    ProjectInfo openedProject;
    if (!readProjectInfo(database, canonicalProjectPath, &openedProject, errorMessage)) {
        closeConnection(&database, connectionName);
        return false;
    }

    m_connectionName = connectionName;
    m_database = database;
    m_projectLock = std::move(projectLock);
    m_currentProject = openedProject;
    if (project != nullptr) {
        *project = openedProject;
    }
    if (errorMessage != nullptr) {
        errorMessage->clear();
    }
    return true;
}

bool ProjectRepository::renameProject(const QString& name, QString* errorMessage)
{
    if (!hasOpenProject()) {
        assignError(errorMessage, QStringLiteral("没有已打开的作品。"));
        return false;
    }
    const QString normalizedName = name.trimmed();
    if (normalizedName.isEmpty()) {
        assignError(errorMessage, QStringLiteral("作品名称不能为空。"));
        return false;
    }
    if (normalizedName == m_currentProject.name) {
        if (errorMessage != nullptr) {
            errorMessage->clear();
        }
        return true;
    }
    if (!m_database.transaction()) {
        assignError(errorMessage,
                    databaseFailure(QStringLiteral("无法开始作品重命名"),
                                    m_database.lastError()));
        return false;
    }
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "UPDATE project_info SET name=? WHERE project_id=?"));
    query.addBindValue(normalizedName);
    query.addBindValue(m_currentProject.id);
    if (!query.exec() || query.numRowsAffected() != 1) {
        const QString failure = databaseFailure(QStringLiteral("无法保存作品名称"),
                                                query.lastError());
        m_database.rollback();
        assignError(errorMessage, failure);
        return false;
    }
    if (!m_database.commit()) {
        const QString failure = databaseFailure(QStringLiteral("无法提交作品名称"),
                                                m_database.lastError());
        m_database.rollback();
        assignError(errorMessage, failure);
        return false;
    }
    m_currentProject.name = normalizedName;
    if (errorMessage != nullptr) {
        errorMessage->clear();
    }
    return true;
}

bool ProjectRepository::loadDraft(ProjectDraft* draft,
                                  QString* errorMessage) const
{
    if (!hasOpenProject()) {
        assignError(errorMessage, QStringLiteral("没有已打开的作品。"));
        return false;
    }

    // 外部工具可能关闭外键约束写入孤立关联，不能在保存时静默丢弃。
    {
        QSqlQuery references(m_database);
        if (!references.exec(QStringLiteral("PRAGMA foreign_key_check(scene_bible_items)"))
            || references.next() || references.lastError().isValid()) {
            assignError(errorMessage, QStringLiteral("场次设定关联已损坏，原文件已保留。"));
            return false;
        }
    }

    QSqlQuery briefQuery(m_database);
    if (!briefQuery.exec(QStringLiteral(
            "SELECT description, genre, theme, target_audience, tone, target_duration, "
            "language, platform_direction, required_elements, forbidden_elements, "
            "story_development_json "
            "FROM creative_brief WHERE singleton=1"))
        || !briefQuery.next()) {
        assignError(errorMessage,
                    databaseFailure(QStringLiteral("无法读取创作简报，作品数据库已保留"),
                                    briefQuery.lastError()));
        return false;
    }

    ProjectDraft loaded;
    loaded.brief.description = briefQuery.value(0).toString();
    loaded.brief.genre = briefQuery.value(1).toString();
    loaded.brief.theme = briefQuery.value(2).toString();
    loaded.brief.targetAudience = briefQuery.value(3).toString();
    loaded.brief.tone = briefQuery.value(4).toString();
    loaded.brief.targetDuration = briefQuery.value(5).toString();
    loaded.brief.language = briefQuery.value(6).toString();
    loaded.brief.platformDirection = briefQuery.value(7).toString();
    loaded.brief.requiredElements = briefQuery.value(8).toString();
    loaded.brief.forbiddenElements = briefQuery.value(9).toString();
    if (!readStoryDevelopment(briefQuery.value(10).toString(), &loaded.brief)) {
        assignError(errorMessage, QStringLiteral("全剧故事开发信息无效，作品数据库已保留。"));
        return false;
    }
    briefQuery.finish();

    QSqlQuery projectStatusQuery(m_database);
    if (!projectStatusQuery.exec(QStringLiteral(
            "SELECT content_status FROM project_info WHERE singleton=1"))
        || !projectStatusQuery.next()) {
        assignError(errorMessage, QStringLiteral("无法读取作品确认状态，作品数据库已保留。"));
        return false;
    }
    loaded.contentStatus = projectStatusQuery.value(0).toString();
    projectStatusQuery.finish();
    if (loaded.contentStatus != QStringLiteral("draft")
        && loaded.contentStatus != QStringLiteral("confirmed")) {
        assignError(errorMessage, QStringLiteral("作品确认状态无效，作品数据库已保留。"));
        return false;
    }

    QSet<QString> bibleItemIds;
    QSet<QString> scriptBlockIds;
    QSet<QString> shotIds;
    QSet<QString> visualReferenceIds;
    QSet<QString> mediaAssetIds;
    QSqlQuery bibleQuery(m_database);
    if (!bibleQuery.exec(QStringLiteral(
            "SELECT item_id, item_type, name, description, content_status, "
            "certainty_status, details_json, references_json "
            "FROM bible_items ORDER BY name COLLATE NOCASE, item_id"))) {
        assignError(errorMessage,
                    databaseFailure(QStringLiteral("无法读取全剧角色和地点"),
                                    bibleQuery.lastError()));
        return false;
    }
    while (bibleQuery.next()) {
        BibleItemDraft item;
        item.id = bibleQuery.value(0).toString();
        item.itemType = bibleQuery.value(1).toString();
        item.name = bibleQuery.value(2).toString();
        item.description = bibleQuery.value(3).toString();
        item.contentStatus = bibleQuery.value(4).toString();
        item.certaintyStatus = bibleQuery.value(5).toString();
        const QJsonDocument detailsDocument = QJsonDocument::fromJson(
            bibleQuery.value(6).toByteArray());
        const QJsonDocument referencesDocument = QJsonDocument::fromJson(
            bibleQuery.value(7).toByteArray());
        bool detailsValid = detailsDocument.isObject();
        if (detailsDocument.isObject()) {
            item.details = detailsDocument.object().toVariantMap();
            for (auto detail = item.details.cbegin(); detail != item.details.cend(); ++detail) {
                if (!biblecatalog::isDetailField(item.itemType, detail.key())
                    || !detail.value().canConvert<QString>()) {
                    detailsValid = false;
                    break;
                }
            }
        }
        bool referencesValid = referencesDocument.isArray();
        if (referencesValid) {
            for (const QJsonValue& value : referencesDocument.array()) {
                if (!value.isObject()) {
                    referencesValid = false;
                    break;
                }
                const QJsonObject object = value.toObject();
                BibleItemDraft::Reference reference;
                reference.source = object.value(QStringLiteral("source")).toString();
                reference.purpose = object.value(QStringLiteral("purpose")).toString();
                if (reference.source.trimmed().isEmpty()
                    || reference.purpose.trimmed().isEmpty()) {
                    referencesValid = false;
                    break;
                }
                item.references.append(reference);
            }
        }
        if (QUuid::fromString(item.id).isNull() || item.name.trimmed().isEmpty()
            || !biblecatalog::isItemType(item.itemType)
            || (item.contentStatus != QStringLiteral("draft")
                && item.contentStatus != QStringLiteral("confirmed"))
            || !biblecatalog::isCertaintyStatus(item.certaintyStatus)
            || !detailsValid || !referencesValid
            || bibleItemIds.contains(item.id)) {
            assignError(errorMessage, QStringLiteral("创作圣经数据无效，作品数据库已保留。"));
            return false;
        }
        bibleItemIds.insert(item.id);
        loaded.bibleItems.append(item);
    }

    QSqlQuery mediaAssetQuery(m_database);
    if (!mediaAssetQuery.exec(QStringLiteral(
            "SELECT asset_id, media_type, source_name, relative_path, format, sha256, "
            "file_size, source_type, rights_status, created_at "
            "FROM media_assets ORDER BY created_at, asset_id"))) {
        assignError(errorMessage,
                    databaseFailure(QStringLiteral("无法读取作品媒体素材"),
                                    mediaAssetQuery.lastError()));
        return false;
    }
    while (mediaAssetQuery.next()) {
        MediaAssetDraft asset;
        asset.id = mediaAssetQuery.value(0).toString();
        asset.mediaType = mediaAssetQuery.value(1).toString();
        asset.sourceName = mediaAssetQuery.value(2).toString();
        asset.relativePath = mediaAssetQuery.value(3).toString();
        asset.format = mediaAssetQuery.value(4).toString();
        asset.sha256 = mediaAssetQuery.value(5).toString();
        asset.fileSize = mediaAssetQuery.value(6).toLongLong();
        asset.sourceType = mediaAssetQuery.value(7).toString();
        asset.rightsStatus = mediaAssetQuery.value(8).toString();
        asset.createdAt = mediaAssetQuery.value(9).toString();
        if (!validateMediaAsset(asset, errorMessage) || mediaAssetIds.contains(asset.id)) {
            if (errorMessage != nullptr && errorMessage->isEmpty()) {
                *errorMessage = QStringLiteral("作品媒体素材身份重复，数据库已保留。");
            }
            return false;
        }
        mediaAssetIds.insert(asset.id);
        loaded.mediaAssets.append(asset);
    }

    QSqlQuery episodeQuery(m_database);
    if (!episodeQuery.exec(QStringLiteral(
            "SELECT episode_id, title, position, content_status FROM episodes "
            "ORDER BY position, episode_id"))) {
        assignError(errorMessage,
                    databaseFailure(QStringLiteral("无法读取剧集列表"),
                                    episodeQuery.lastError()));
        return false;
    }
    while (episodeQuery.next()) {
        EpisodeDraft episode;
        episode.id = episodeQuery.value(0).toString();
        episode.title = episodeQuery.value(1).toString();
        episode.sortOrder = episodeQuery.value(2).toInt();
        episode.contentStatus = episodeQuery.value(3).toString();
        if (QUuid::fromString(episode.id).isNull() || episode.title.trimmed().isEmpty()
            || episode.sortOrder < 0
            || (episode.contentStatus != QStringLiteral("draft")
                && episode.contentStatus != QStringLiteral("confirmed")
                && episode.contentStatus != QStringLiteral("suggestion"))) {
            assignError(errorMessage, QStringLiteral("剧集数据无效，作品数据库已保留。"));
            return false;
        }

        QSqlQuery episodeBriefQuery(m_database);
        episodeBriefQuery.prepare(QStringLiteral(
            "SELECT description, genre, theme, target_audience, tone, target_duration, "
            "language, platform_direction, required_elements, forbidden_elements, "
            "story_development_json "
            "FROM episode_brief WHERE episode_id=?"));
        episodeBriefQuery.addBindValue(episode.id);
        if (!episodeBriefQuery.exec() || !episodeBriefQuery.next()) {
            assignError(errorMessage,
                        QStringLiteral("无法读取剧集创作简报，作品数据库已保留。"));
            return false;
        }
        episode.brief.description = episodeBriefQuery.value(0).toString();
        episode.brief.genre = episodeBriefQuery.value(1).toString();
        episode.brief.theme = episodeBriefQuery.value(2).toString();
        episode.brief.targetAudience = episodeBriefQuery.value(3).toString();
        episode.brief.tone = episodeBriefQuery.value(4).toString();
        episode.brief.targetDuration = episodeBriefQuery.value(5).toString();
        episode.brief.language = episodeBriefQuery.value(6).toString();
        episode.brief.platformDirection = episodeBriefQuery.value(7).toString();
        episode.brief.requiredElements = episodeBriefQuery.value(8).toString();
        episode.brief.forbiddenElements = episodeBriefQuery.value(9).toString();
        if (!readStoryDevelopment(episodeBriefQuery.value(10).toString(), &episode.brief)) {
            assignError(errorMessage, QStringLiteral("剧集故事开发信息无效，作品数据库已保留。"));
            return false;
        }

        QSqlQuery scriptQuery(m_database);
        scriptQuery.prepare(QStringLiteral(
            "SELECT content FROM episode_script_draft WHERE episode_id=?"));
        scriptQuery.addBindValue(episode.id);
        if (!scriptQuery.exec() || !scriptQuery.next()) {
            assignError(errorMessage,
                        QStringLiteral("无法读取剧集剧本草稿，作品数据库已保留。"));
            return false;
        }
        episode.scriptText = scriptQuery.value(0).toString();

        QSqlQuery sceneQuery(m_database);
        sceneQuery.prepare(QStringLiteral(
            "SELECT scene_id, position, title, goal, conflict_or_turn, "
            "target_duration_seconds, content_status, breakdown_json FROM scenes "
            "WHERE episode_id=? ORDER BY position, scene_id"));
        sceneQuery.addBindValue(episode.id);
        if (!sceneQuery.exec()) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法读取场次列表"),
                                        sceneQuery.lastError()));
            return false;
        }
        while (sceneQuery.next()) {
            SceneDraft scene;
            scene.id = sceneQuery.value(0).toString();
            scene.sortOrder = sceneQuery.value(1).toInt();
            scene.title = sceneQuery.value(2).toString();
            scene.goal = sceneQuery.value(3).toString();
            scene.conflictOrTurn = sceneQuery.value(4).toString();
            scene.targetDurationSeconds = sceneQuery.value(5).toInt();
            scene.contentStatus = sceneQuery.value(6).toString();
            QJsonParseError parseError;
            const auto breakdown = QJsonDocument::fromJson(sceneQuery.value(7).toString().toUtf8(), &parseError);
            if (parseError.error != QJsonParseError::NoError || !breakdown.isObject()) {
                assignError(errorMessage, QStringLiteral("场次信息数据损坏，作品数据库已保留。"));
                return false;
            }
            if (!readSceneBreakdown(breakdown.object(), &scene.breakdown, errorMessage)) return false;
            if (!loadSceneReferences(m_database, scene.id, &scene.bibleItemIds, errorMessage)
                || !validateSceneBibleReferences(scene.bibleItemIds, loaded.bibleItems, errorMessage)) return false;
            if (QUuid::fromString(scene.id).isNull() || scene.sortOrder < 0
                || scene.targetDurationSeconds < 0 || scene.targetDurationSeconds > 86400
                || (scene.contentStatus != QStringLiteral("draft")
                    && scene.contentStatus != QStringLiteral("confirmed")
                    && scene.contentStatus != QStringLiteral("suggestion"))) {
                assignError(errorMessage, QStringLiteral("场次数据无效，作品数据库已保留。"));
                return false;
            }
            episode.scenes.append(scene);
        }
        QSet<QString> episodeSceneIds;
        for (const SceneDraft& scene : episode.scenes) {
            episodeSceneIds.insert(scene.id);
        }
        QSet<int> blockPositions;
        QSqlQuery blockQuery(m_database);
        blockQuery.prepare(QStringLiteral(
            "SELECT block_id, scene_id, position, block_type, content, content_status "
            "FROM script_blocks WHERE episode_id=? ORDER BY position, block_id"));
        blockQuery.addBindValue(episode.id);
        if (!blockQuery.exec()) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法读取结构化剧本段落"),
                                        blockQuery.lastError()));
            return false;
        }
        while (blockQuery.next()) {
            ScriptBlockDraft block;
            block.id = blockQuery.value(0).toString();
            block.sceneId = blockQuery.value(1).toString();
            block.sortOrder = blockQuery.value(2).toInt();
            block.blockType = blockQuery.value(3).toString();
            block.text = blockQuery.value(4).toString();
            block.contentStatus = blockQuery.value(5).toString();
            if (QUuid::fromString(block.id).isNull()
                || !scriptcatalog::isBlockType(block.blockType)
                || block.sortOrder < 0 || blockPositions.contains(block.sortOrder)
                || scriptBlockIds.contains(block.id)
                || (!block.sceneId.isEmpty() && !episodeSceneIds.contains(block.sceneId))
                || (block.contentStatus != QStringLiteral("draft")
                    && block.contentStatus != QStringLiteral("confirmed")
                    && block.contentStatus != QStringLiteral("suggestion"))) {
                assignError(errorMessage,
                            QStringLiteral("结构化剧本段落数据无效，作品数据库已保留。"));
                return false;
            }
            scriptBlockIds.insert(block.id);
            blockPositions.insert(block.sortOrder);
            episode.scriptBlocks.append(block);
        }
        if (episode.scriptBlocks.isEmpty()) {
            assignError(errorMessage,
                        QStringLiteral("剧集缺少剧本段落，作品数据库已保留。"));
            return false;
        }
        if (composeScriptText(episode.scriptBlocks) != episode.scriptText) {
            assignError(errorMessage,
                        QStringLiteral("剧本段落与兼容正文不一致，作品数据库已保留。"));
            return false;
        }
        QSet<QString> episodeScriptBlockIds;
        for (const ScriptBlockDraft& block : episode.scriptBlocks) {
            episodeScriptBlockIds.insert(block.id);
        }
        QSet<QString> episodeShotIds;
        QSet<int> shotPositions;
        QSqlQuery shotQuery(m_database);
        shotQuery.prepare(QStringLiteral(
            "SELECT shot_id, scene_id, position, title, description, content_status, design_json, workflow_status, design_candidates_json "
            "FROM shots WHERE episode_id=? ORDER BY position, shot_id"));
        shotQuery.addBindValue(episode.id);
        if (!shotQuery.exec()) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法读取镜头列表"),
                                        shotQuery.lastError()));
            return false;
        }
        while (shotQuery.next()) {
            ShotDraft shot;
            shot.id = shotQuery.value(0).toString();
            shot.sceneId = shotQuery.value(1).toString();
            shot.sortOrder = shotQuery.value(2).toInt();
            shot.title = shotQuery.value(3).toString();
            shot.description = shotQuery.value(4).toString();
            shot.contentStatus = shotQuery.value(5).toString();
            shot.workflowStatus = shotQuery.value(7).toString();
            const auto design = QJsonDocument::fromJson(shotQuery.value(6).toByteArray());
            if (!design.isObject() || !readShotDesign(design.object(), &shot.design, errorMessage)) {
                if (errorMessage && errorMessage->isEmpty())
                    *errorMessage = QStringLiteral("镜头设计数据无效，作品数据库已保留。");
                return false;
            }
            const auto candidates = QJsonDocument::fromJson(shotQuery.value(8).toByteArray());
            if (!candidates.isArray()
                || !readShotDesignCandidates(candidates.array(), &shot.designCandidates, errorMessage)) {
                if (errorMessage && errorMessage->isEmpty())
                    *errorMessage = QStringLiteral("镜头设计候选数据无效，作品数据库已保留。");
                return false;
            }
            if (QUuid::fromString(shot.id).isNull()
                || !episodeSceneIds.contains(shot.sceneId)
                || shot.sortOrder < 0 || shotPositions.contains(shot.sortOrder)
                || scriptBlockIds.contains(shot.id) || shotIds.contains(shot.id)
                || !isShotWorkflowStatus(shot.workflowStatus)
                || (shot.contentStatus != QStringLiteral("draft")
                    && shot.contentStatus != QStringLiteral("confirmed")
                    && shot.contentStatus != QStringLiteral("suggestion"))) {
                assignError(errorMessage, QStringLiteral("镜头数据无效，作品数据库已保留。"));
                return false;
            }
            episodeShotIds.insert(shot.id);
            shotIds.insert(shot.id);
            shotPositions.insert(shot.sortOrder);
            episode.shots.append(shot);
        }
        const auto appendShotReferences = [&](const QString& table,
                                              const QString& column,
                                              QStringList ShotDraft::*member) {
            QSqlQuery query(m_database);
            query.prepare(QStringLiteral("SELECT shot_id, ") + column
                          + QStringLiteral(" FROM ") + table
                          + QStringLiteral(" ORDER BY shot_id, ") + column);
            if (!query.exec()) {
                assignError(errorMessage,
                            databaseFailure(QStringLiteral("无法读取镜头关联"),
                                            query.lastError()));
                return false;
            }
            while (query.next()) {
                const QString shotId = query.value(0).toString();
                const QString targetId = query.value(1).toString();
                auto found = std::find_if(episode.shots.begin(), episode.shots.end(),
                    [&shotId](const ShotDraft& shot) { return shot.id == shotId; });
                if (found == episode.shots.end()) {
                    continue;
                }
                ((*found).*member).append(targetId);
            }
            return true;
        };
        if (!appendShotReferences(QStringLiteral("shot_script_blocks"),
                                  QStringLiteral("block_id"), &ShotDraft::scriptBlockIds)
            || !appendShotReferences(QStringLiteral("shot_bible_items"),
                                     QStringLiteral("item_id"), &ShotDraft::bibleItemIds)) {
            return false;
        }
        QSqlQuery shotMediaQuery(m_database);
        shotMediaQuery.prepare(QStringLiteral(
            "SELECT relation.shot_id, relation.asset_id, relation.usage, relation.position "
            "FROM shot_media_assets AS relation "
            "JOIN shots ON shots.shot_id=relation.shot_id "
            "WHERE shots.episode_id=? ORDER BY relation.shot_id, relation.position, relation.asset_id"));
        shotMediaQuery.addBindValue(episode.id);
        if (!shotMediaQuery.exec()) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法读取镜头媒体关联"),
                                        shotMediaQuery.lastError()));
            return false;
        }
        while (shotMediaQuery.next()) {
            const QString shotId = shotMediaQuery.value(0).toString();
            auto shot = std::find_if(episode.shots.begin(), episode.shots.end(),
                [&shotId](const ShotDraft& item) { return item.id == shotId; });
            if (shot == episode.shots.end()) {
                assignError(errorMessage, QStringLiteral("镜头媒体关联引用了不存在的镜头。"));
                return false;
            }
            shot->mediaAssets.append(ShotMediaLinkDraft{
                shotMediaQuery.value(1).toString(),
                shotMediaQuery.value(2).toString(),
                shotMediaQuery.value(3).toInt()
            });
        }
        for (const ShotDraft& shot : episode.shots) {
            for (const QString& blockId : shot.scriptBlockIds) {
                if (!episodeScriptBlockIds.contains(blockId)) {
                    assignError(errorMessage,
                                QStringLiteral("镜头引用了不存在的剧本段落，作品数据库已保留。"));
                    return false;
                }
            }
            for (const QString& itemId : shot.bibleItemIds) {
                if (!bibleItemIds.contains(itemId)) {
                    assignError(errorMessage,
                                QStringLiteral("镜头引用了不存在的创作圣经条目，作品数据库已保留。"));
                    return false;
                }
            }
            QSet<QString> linkedAssetIds;
            QSet<int> mediaPositions;
            for (const ShotMediaLinkDraft& link : shot.mediaAssets) {
                const auto asset = std::find_if(loaded.mediaAssets.cbegin(),
                    loaded.mediaAssets.cend(), [&link](const MediaAssetDraft& candidate) {
                        return candidate.id == link.assetId;
                    });
                if (asset == loaded.mediaAssets.cend()
                    || !isShotMediaUsage(asset->mediaType, link.usage)
                    || linkedAssetIds.contains(link.assetId)
                    || link.sortOrder < 0 || mediaPositions.contains(link.sortOrder)) {
                    assignError(errorMessage,
                                QStringLiteral("镜头媒体关联数据无效，作品数据库已保留。"));
                    return false;
                }
                linkedAssetIds.insert(link.assetId);
                mediaPositions.insert(link.sortOrder);
            }
        }
        QSqlQuery visualReferenceQuery(m_database);
        visualReferenceQuery.prepare(QStringLiteral(
            "SELECT reference_id, title, description, usage, scene_id, assets_json "
            "FROM visual_references WHERE episode_id=? ORDER BY created_at, reference_id"));
        visualReferenceQuery.addBindValue(episode.id);
        if (!visualReferenceQuery.exec()) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法读取视觉参考条目"),
                                        visualReferenceQuery.lastError()));
            return false;
        }
        QSet<QString> episodeReferenceIds;
        const QStringList validReferenceUsages{
            QStringLiteral("character_appearance"), QStringLiteral("location"),
            QStringLiteral("composition"), QStringLiteral("costume"),
            QStringLiteral("prop"), QStringLiteral("emotion"),
            QStringLiteral("lighting"), QStringLiteral("color"),
            QStringLiteral("style")};
        while (visualReferenceQuery.next()) {
            VisualReferenceDraft reference;
            reference.id = visualReferenceQuery.value(0).toString();
            reference.title = visualReferenceQuery.value(1).toString();
            reference.description = visualReferenceQuery.value(2).toString();
            reference.usage = visualReferenceQuery.value(3).toString();
            reference.sceneId = visualReferenceQuery.value(4).toString();
            const auto assets = QJsonDocument::fromJson(visualReferenceQuery.value(5).toString().toUtf8());
            if (!assets.isArray() || !validateVisualAssets(assets.array(), errorMessage)) return false;
            reference.assets = assets.array().toVariantList();
            if (QUuid::fromString(reference.id).isNull()
                || reference.title.trimmed().isEmpty()
                || !episodeSceneIds.contains(reference.sceneId)
                || episodeReferenceIds.contains(reference.id)
                || visualReferenceIds.contains(reference.id)
                || !validReferenceUsages.contains(reference.usage)) {
                assignError(errorMessage,
                            QStringLiteral("视觉参考条目数据无效，作品数据库已保留。"));
                return false;
            }
            episodeReferenceIds.insert(reference.id);
            visualReferenceIds.insert(reference.id);
            episode.visualReferences.append(reference);
        }
        const auto appendVisualReferences = [&](const QString& table,
                                                const QString& column,
                                                QStringList VisualReferenceDraft::*member) {
            QSqlQuery query(m_database);
            query.prepare(QStringLiteral("SELECT reference_id, ") + column
                          + QStringLiteral(" FROM ") + table
                          + QStringLiteral(" ORDER BY reference_id, ") + column);
            if (!query.exec()) {
                assignError(errorMessage,
                            databaseFailure(QStringLiteral("无法读取视觉参考关联"),
                                            query.lastError()));
                return false;
            }
            while (query.next()) {
                const QString referenceId = query.value(0).toString();
                const QString targetId = query.value(1).toString();
                auto found = std::find_if(episode.visualReferences.begin(),
                    episode.visualReferences.end(), [&referenceId](const VisualReferenceDraft& ref) {
                        return ref.id == referenceId;
                    });
                if (found == episode.visualReferences.end()) {
                    continue;
                }
                ((*found).*member).append(targetId);
            }
            return true;
        };
        if (!appendVisualReferences(QStringLiteral("visual_reference_shots"),
                                     QStringLiteral("shot_id"),
                                     &VisualReferenceDraft::shotIds)
            || !appendVisualReferences(QStringLiteral("visual_reference_bible_items"),
                                       QStringLiteral("item_id"),
                                       &VisualReferenceDraft::bibleItemIds)) {
            return false;
        }
        for (const VisualReferenceDraft& reference : episode.visualReferences) {
            if (!validateVisualAssets(QJsonArray::fromVariantList(reference.assets), errorMessage)) return false;
            for (const QString& shotId : reference.shotIds) {
                if (!episodeShotIds.contains(shotId)) {
                    assignError(errorMessage,
                                QStringLiteral("视觉参考关联了不存在的镜头，作品数据库已保留。"));
                    return false;
                }
            }
            for (const QString& itemId : reference.bibleItemIds) {
                if (!bibleItemIds.contains(itemId)) {
                    assignError(errorMessage,
                                QStringLiteral("视觉参考关联了不存在的创作圣经条目，作品数据库已保留。"));
                    return false;
                }
            }
        }
        QSqlQuery versionQuery(m_database);
        versionQuery.prepare(QStringLiteral(
            "SELECT version_id, language, version_type, content_status, source_version_id, "
            "script_blocks_json FROM script_versions WHERE episode_id=? "
            "ORDER BY created_at, rowid"));
        versionQuery.addBindValue(episode.id);
        if (!versionQuery.exec()) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法读取剧本版本"),
                                        versionQuery.lastError()));
            return false;
        }
        QSet<QString> versionIds;
        while (versionQuery.next()) {
            ScriptVersionDraft version;
            version.id = versionQuery.value(0).toString();
            version.language = versionQuery.value(1).toString();
            version.versionType = versionQuery.value(2).toString();
            version.contentStatus = versionQuery.value(3).toString();
            version.sourceVersionId = versionQuery.value(4).toString();
            if (QUuid::fromString(version.id).isNull() || versionIds.contains(version.id)
                || version.language.trimmed().isEmpty()
                || !scriptcatalog::isVersionType(version.versionType)
                || !scriptcatalog::isVersionStatus(version.contentStatus)
                || !readScriptBlocks(versionQuery.value(5).toString(), &version.blocks,
                                     QSet<QString>())) {
                assignError(errorMessage, QStringLiteral("剧本版本数据无效，作品数据库已保留。"));
                return false;
            }
            versionIds.insert(version.id);
            episode.scriptVersions.append(version);
        }
        for (const ScriptVersionDraft& version : episode.scriptVersions) {
            if (!version.sourceVersionId.isEmpty()
                && !versionIds.contains(version.sourceVersionId)) {
                assignError(errorMessage,
                            QStringLiteral("剧本版本来源不存在，作品数据库已保留。"));
                return false;
            }
        }
        QSqlQuery bibleReferenceQuery(m_database);
        bibleReferenceQuery.prepare(QStringLiteral(
            "SELECT item_id FROM episode_bible_items WHERE episode_id=? ORDER BY item_id"));
        bibleReferenceQuery.addBindValue(episode.id);
        if (!bibleReferenceQuery.exec()) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法读取剧集的全剧设定引用"),
                                        bibleReferenceQuery.lastError()));
            return false;
        }
        while (bibleReferenceQuery.next()) {
            const QString itemId = bibleReferenceQuery.value(0).toString();
            if (!bibleItemIds.contains(itemId)) {
                assignError(errorMessage,
                            QStringLiteral("剧集引用了不存在的全剧设定，作品数据库已保留。"));
                return false;
            }
            episode.bibleItemIds.append(itemId);
        }
        loaded.episodes.append(episode);
    }
    QSqlQuery aiTaskQuery(m_database);
    if (!aiTaskQuery.exec(QStringLiteral(
            "SELECT task_id, operation, target_type, target_id, target_title, service_id, "
            "service_name, endpoint, model, status, context_manifest_json, "
            "system_instruction, request_text, candidate_text, error_category, error_message, "
            "usage_json, created_at, updated_at FROM ai_generation_tasks "
            "ORDER BY updated_at DESC, task_id"))) {
        assignError(errorMessage,
                    databaseFailure(QStringLiteral("无法读取 AI 生成任务"),
                                    aiTaskQuery.lastError()));
        return false;
    }
    QSet<QString> aiTaskIds;
    while (aiTaskQuery.next()) {
        AiGenerationTaskDraft task;
        task.id = aiTaskQuery.value(0).toString();
        task.operation = aiTaskQuery.value(1).toString();
        task.targetType = aiTaskQuery.value(2).toString();
        task.targetId = aiTaskQuery.value(3).toString();
        task.targetTitle = aiTaskQuery.value(4).toString();
        task.serviceId = aiTaskQuery.value(5).toString();
        task.serviceName = aiTaskQuery.value(6).toString();
        task.endpoint = aiTaskQuery.value(7).toString();
        task.model = aiTaskQuery.value(8).toString();
        task.status = aiTaskQuery.value(9).toString();
        task.contextManifestJson = aiTaskQuery.value(10).toString();
        task.systemInstruction = aiTaskQuery.value(11).toString();
        task.requestText = aiTaskQuery.value(12).toString();
        task.candidateText = aiTaskQuery.value(13).toString();
        task.errorCategory = aiTaskQuery.value(14).toString();
        task.errorMessage = aiTaskQuery.value(15).toString();
        const QJsonDocument contextDocument = QJsonDocument::fromJson(
            task.contextManifestJson.toUtf8());
        const QJsonDocument usageDocument = QJsonDocument::fromJson(
            aiTaskQuery.value(16).toByteArray());
        task.usage = usageDocument.object().toVariantMap();
        task.createdAt = aiTaskQuery.value(17).toString();
        task.updatedAt = aiTaskQuery.value(18).toString();
        const bool validTarget = task.operation == QStringLiteral("image_generate")
                                    ? task.targetType == QStringLiteral("visual_reference")
                                 : task.operation == QStringLiteral("bible_update_suggest")
                                    ? task.targetType == QStringLiteral("bible_item")
                                 : task.operation == QStringLiteral("video_generate")
                                     ? task.targetType == QStringLiteral("shot")
                                           || task.targetType == QStringLiteral("episode")
                                 : task.operation == QStringLiteral("storyboard_generate")
                                     ? task.targetType == QStringLiteral("episode")
                                           || task.targetType == QStringLiteral("scene")
                                           || task.targetType == QStringLiteral("shot")
                                    : task.targetType == QStringLiteral("project")
                                          || task.targetType == QStringLiteral("episode")
                                          || task.targetType == QStringLiteral("scene")
                                          || task.targetType == QStringLiteral("script_block");
        if (QUuid::fromString(task.id).isNull() || aiTaskIds.contains(task.id)
            || !isAiTaskOperation(task.operation) || !isAiTaskStatus(task.status)
            || !validTarget
            || task.serviceId.trimmed().isEmpty() || task.serviceName.trimmed().isEmpty()
            || task.endpoint.trimmed().isEmpty() || task.model.trimmed().isEmpty()
            || task.requestText.isEmpty() || task.requestText.size() > 1000000
            || task.candidateText.size() > 2000000 || task.errorMessage.size() > 16000
            || !contextDocument.isObject() || !usageDocument.isObject()
            || task.createdAt.isEmpty() || task.updatedAt.isEmpty()) {
            assignError(errorMessage, QStringLiteral("AI 生成任务记录无效，作品数据库已保留。"));
            return false;
        }
        aiTaskIds.insert(task.id);
        loaded.aiGenerationTasks.append(task);
    }
    if (!validateAiVideoTaskRecords(loaded.aiGenerationTasks, loaded.mediaAssets,
                                    loaded.episodes, errorMessage)) {
        return false;
    }
    if (loaded.episodes.isEmpty()) {
        assignError(errorMessage, QStringLiteral("作品至少需要保留一个剧集或短片内容单元。"));
        return false;
    }
    if (!documents::loadImportRecords(m_database, &loaded.documentImports, errorMessage)) {
        return false;
    }
    if (!loadVoiceProfiles(m_database, &loaded.voiceProfiles, errorMessage)
        || !validateVoiceProfiles(loaded, errorMessage)) return false;
    if (!loadDialogueLines(m_database, &loaded.dialogueLines, errorMessage)
        || !validateDialogueLines(loaded, errorMessage) || !validateDialogueAudio(loaded, errorMessage)) return false;
    if (!loadVoiceAuthorizations(m_database, &loaded.voiceAuthorizations, errorMessage) || !validateVoiceAuthorizations(loaded, errorMessage)) return false;
    if (!loadSubtitleTracks(m_database, &loaded.subtitleTracks, errorMessage) || !validateSubtitleTracks(loaded, errorMessage)) return false;
    if (!loadEditSequences(m_database, &loaded.editSequences, errorMessage) || !validateProjectEditSequences(loaded, errorMessage)
        || !validateStoredSequenceHistories(m_database, loaded.editSequences, errorMessage)) return false;
    if (!loadSoundCues(m_database, &loaded.soundCues, errorMessage) || !validateSoundCues(loaded, errorMessage)) return false;
    *draft = loaded;
    if (errorMessage != nullptr) {
        errorMessage->clear();
    }
    return true;
}

bool ProjectRepository::saveDraft(const ProjectDraft& inputDraft,
                                  QString* errorMessage, const QHash<QString, QString>& mergedEpisodes,
                                  const QHash<QString, QString>& mergedTargets, const SequenceHistoryMove* historyMove)
{
    ProjectDraft draft = inputDraft;
    for (EpisodeDraft& episode : draft.episodes) {
        if (episode.scriptBlocks.isEmpty()) {
            ScriptBlockDraft legacyBlock;
            legacyBlock.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            legacyBlock.text = episode.scriptText;
            episode.scriptBlocks.append(legacyBlock);
        } else if (episode.scriptBlocks.size() == 1
                   && episode.scriptBlocks.first().blockType
                          == QStringLiteral("unstructured_text")) {
            episode.scriptBlocks.first().text = episode.scriptText;
        } else {
            episode.scriptText = composeScriptText(episode.scriptBlocks);
        }
    }
    if (!hasOpenProject()) {
        assignError(errorMessage, QStringLiteral("没有已打开的作品，无法保存修改。"));
        return false;
    }
    if (draft.episodes.isEmpty()) {
        assignError(errorMessage, QStringLiteral("作品至少需要保留一个剧集或短片内容单元。"));
        return false;
    }
    if (!platform::probeDirectoryWrite(m_currentProject.path, errorMessage)) return false;
    if (draft.contentStatus != QStringLiteral("draft")
        && draft.contentStatus != QStringLiteral("confirmed")) {
        assignError(errorMessage, QStringLiteral("作品确认状态无效，修改未保存。"));
        return false;
    }

    QSet<QString> episodeIds;
    QSet<QString> sceneIds;
    QSet<QString> scriptBlockIds;
    QSet<QString> scriptVersionIds;
    QSet<QString> shotIds;
    QSet<QString> visualReferenceIds;
    QSet<QString> bibleItemIds;
    QSet<QString> mediaAssetIds;
    QSet<QString> bibleIdentities;
    QSet<int> episodePositions;
    QSet<QString> aiTaskIds;
    for (const AiGenerationTaskDraft& task : draft.aiGenerationTasks) {
        const QJsonDocument contextDocument = QJsonDocument::fromJson(
            task.contextManifestJson.toUtf8());
        const bool validTarget = task.operation == QStringLiteral("image_generate")
                                    ? task.targetType == QStringLiteral("visual_reference")
                                 : task.operation == QStringLiteral("bible_update_suggest")
                                    ? task.targetType == QStringLiteral("bible_item")
                                 : task.operation == QStringLiteral("video_generate")
                                     ? task.targetType == QStringLiteral("shot")
                                           || task.targetType == QStringLiteral("episode")
                                 : task.operation == QStringLiteral("storyboard_generate")
                                     ? task.targetType == QStringLiteral("episode")
                                           || task.targetType == QStringLiteral("scene")
                                           || task.targetType == QStringLiteral("shot")
                                    : task.targetType == QStringLiteral("project")
                                          || task.targetType == QStringLiteral("episode")
                                          || task.targetType == QStringLiteral("scene")
                                          || task.targetType == QStringLiteral("script_block");
        if (QUuid::fromString(task.id).isNull() || aiTaskIds.contains(task.id)
            || !isAiTaskOperation(task.operation) || !isAiTaskStatus(task.status)
            || !validTarget
            || task.serviceId.trimmed().isEmpty() || task.serviceName.trimmed().isEmpty()
            || task.endpoint.trimmed().isEmpty() || task.model.trimmed().isEmpty()
            || task.requestText.isEmpty() || task.requestText.size() > 1000000
            || task.candidateText.size() > 2000000 || task.errorMessage.size() > 16000
            || !contextDocument.isObject() || task.createdAt.isEmpty()
            || task.updatedAt.isEmpty()) {
            assignError(errorMessage, QStringLiteral("AI 生成任务记录无效，修改未保存。"));
            return false;
        }
        aiTaskIds.insert(task.id);
    }
    for (const BibleItemDraft& item : draft.bibleItems) {
        const QString identity = biblecatalog::identityKey(item.itemType, item.name, item.details);
        if (QUuid::fromString(item.id).isNull() || item.name.trimmed().isEmpty()
            || !biblecatalog::isItemType(item.itemType)
            || bibleIdentities.contains(identity)
            || bibleItemIds.contains(item.id)
            || (item.contentStatus != QStringLiteral("draft")
                && item.contentStatus != QStringLiteral("confirmed"))
            || !biblecatalog::isCertaintyStatus(item.certaintyStatus)) {
            assignError(errorMessage, QStringLiteral("创作圣经条目身份、名称或状态无效，修改未保存。"));
            return false;
        }
        for (auto detail = item.details.cbegin(); detail != item.details.cend(); ++detail) {
            if (!biblecatalog::isDetailField(item.itemType, detail.key())
                || !detail.value().canConvert<QString>()) {
                assignError(errorMessage, QStringLiteral("创作圣经字段无效，修改未保存。"));
                return false;
            }
        }
        for (const BibleItemDraft::Reference& reference : item.references) {
            if (reference.source.trimmed().isEmpty() || reference.purpose.trimmed().isEmpty()) {
                assignError(errorMessage,
                            QStringLiteral("参考资料必须填写来源和参考用途，修改未保存。"));
                return false;
            }
        }
        bibleIdentities.insert(identity);
        bibleItemIds.insert(item.id);
    }
    for (const MediaAssetDraft& asset : draft.mediaAssets) {
        if (!validateMediaAsset(asset, errorMessage) || mediaAssetIds.contains(asset.id)) {
            if (errorMessage != nullptr && errorMessage->isEmpty()) {
                *errorMessage = QStringLiteral("作品媒体素材身份重复，修改未保存。");
            }
            return false;
        }
        mediaAssetIds.insert(asset.id);
    }
    for (const EpisodeDraft& episode : draft.episodes) {
        if (QUuid::fromString(episode.id).isNull() || episode.title.trimmed().isEmpty()
            || episode.sortOrder < 0 || episodeIds.contains(episode.id)
            || episodePositions.contains(episode.sortOrder)
            || (episode.contentStatus != QStringLiteral("draft")
                && episode.contentStatus != QStringLiteral("confirmed")
                && episode.contentStatus != QStringLiteral("suggestion"))) {
            assignError(errorMessage, QStringLiteral("剧集身份、名称或顺序无效，修改未保存。"));
            return false;
        }
        episodeIds.insert(episode.id);
        episodePositions.insert(episode.sortOrder);
        QSet<int> scenePositions;
        QSet<QString> episodeSceneIds;
        QSet<QString> episodeBibleItemIds;
        for (const QString& itemId : episode.bibleItemIds) {
            if (!bibleItemIds.contains(itemId) || episodeBibleItemIds.contains(itemId)) {
                assignError(errorMessage, QStringLiteral("剧集引用的全剧设定无效，修改未保存。"));
                return false;
            }
            episodeBibleItemIds.insert(itemId);
        }
        for (const SceneDraft& scene : episode.scenes) {
            if (!validateSceneBreakdown(scene.breakdown, errorMessage)) return false;
            if (!validateSceneBibleReferences(scene.bibleItemIds, draft.bibleItems, errorMessage)) return false;
            if (QUuid::fromString(scene.id).isNull() || scene.sortOrder < 0
                || sceneIds.contains(scene.id) || scenePositions.contains(scene.sortOrder)
                || (scene.contentStatus != QStringLiteral("draft")
                    && scene.contentStatus != QStringLiteral("confirmed")
                    && scene.contentStatus != QStringLiteral("suggestion"))) {
                assignError(errorMessage, QStringLiteral("场次身份或顺序无效，修改未保存。"));
                return false;
            }
            sceneIds.insert(scene.id);
            episodeSceneIds.insert(scene.id);
            scenePositions.insert(scene.sortOrder);
        }
        QSet<int> scriptBlockPositions;
        for (const ScriptBlockDraft& block : episode.scriptBlocks) {
            if (QUuid::fromString(block.id).isNull()
                || !scriptcatalog::isBlockType(block.blockType)
                || block.sortOrder < 0 || scriptBlockPositions.contains(block.sortOrder)
                || scriptBlockIds.contains(block.id)
                || (!block.sceneId.isEmpty() && !episodeSceneIds.contains(block.sceneId))
                || (block.contentStatus != QStringLiteral("draft")
                    && block.contentStatus != QStringLiteral("confirmed")
                    && block.contentStatus != QStringLiteral("suggestion"))) {
                assignError(errorMessage,
                            QStringLiteral("剧本段落身份、类型、顺序或所属场次无效，修改未保存。"));
                return false;
            }
            scriptBlockIds.insert(block.id);
            scriptBlockPositions.insert(block.sortOrder);
        }
        QSet<QString> episodeScriptBlockIds;
        for (const ScriptBlockDraft& block : episode.scriptBlocks) {
            episodeScriptBlockIds.insert(block.id);
        }
        QSet<QString> episodeShotIds;
        QSet<int> shotPositions;
        for (const ShotDraft& shot : episode.shots) {
            if (QUuid::fromString(shot.id).isNull() || shotIds.contains(shot.id)
                || !episodeSceneIds.contains(shot.sceneId) || shot.sortOrder < 0
                || shotPositions.contains(shot.sortOrder) || shot.title.trimmed().isEmpty()
                || !isShotWorkflowStatus(shot.workflowStatus)
                || (shot.contentStatus != QStringLiteral("draft")
                    && shot.contentStatus != QStringLiteral("confirmed")
                    && shot.contentStatus != QStringLiteral("suggestion"))) {
                assignError(errorMessage,
                            QStringLiteral("镜头身份、场次、顺序或状态无效，修改未保存。"));
                return false;
            }
            if (!validateShotDesign(shot.design, errorMessage)) return false;
            if (!validateShotDesignCandidates(shot.designCandidates, errorMessage)) return false;
            QSet<QString> linkedBlocks;
            for (const QString& blockId : shot.scriptBlockIds) {
                if (!episodeScriptBlockIds.contains(blockId) || linkedBlocks.contains(blockId)) {
                    assignError(errorMessage,
                                QStringLiteral("镜头关联的剧本段落无效，修改未保存。"));
                    return false;
                }
                linkedBlocks.insert(blockId);
            }
            QSet<QString> linkedBibleItems;
            for (const QString& itemId : shot.bibleItemIds) {
                if (!bibleItemIds.contains(itemId) || linkedBibleItems.contains(itemId)) {
                    assignError(errorMessage,
                                QStringLiteral("镜头关联的创作圣经条目无效，修改未保存。"));
                    return false;
                }
                linkedBibleItems.insert(itemId);
            }
            QSet<QString> linkedMediaAssets;
            QSet<int> mediaPositions;
            for (const ShotMediaLinkDraft& link : shot.mediaAssets) {
                const auto asset = std::find_if(draft.mediaAssets.cbegin(),
                    draft.mediaAssets.cend(), [&link](const MediaAssetDraft& candidate) {
                        return candidate.id == link.assetId;
                    });
                if (asset == draft.mediaAssets.cend()
                    || !isShotMediaUsage(asset->mediaType, link.usage)
                    || linkedMediaAssets.contains(link.assetId)
                    || link.sortOrder < 0 || mediaPositions.contains(link.sortOrder)) {
                    assignError(errorMessage,
                                QStringLiteral("镜头媒体素材或用途关联无效，修改未保存。"));
                    return false;
                }
                linkedMediaAssets.insert(link.assetId);
                mediaPositions.insert(link.sortOrder);
            }
            shotIds.insert(shot.id);
            episodeShotIds.insert(shot.id);
            shotPositions.insert(shot.sortOrder);
        }
        QSet<QString> episodeReferenceIds;
        const QStringList allowedReferenceUsages{
            QStringLiteral("character_appearance"), QStringLiteral("location"),
            QStringLiteral("composition"), QStringLiteral("costume"),
            QStringLiteral("prop"), QStringLiteral("emotion"),
            QStringLiteral("lighting"), QStringLiteral("color"),
            QStringLiteral("style")};
        for (const VisualReferenceDraft& reference : episode.visualReferences) {
            if (!validateVisualAssets(QJsonArray::fromVariantList(reference.assets), errorMessage)) return false;
            if (QUuid::fromString(reference.id).isNull()
                || visualReferenceIds.contains(reference.id)
                || !episodeSceneIds.contains(reference.sceneId)
                || reference.title.trimmed().isEmpty()
                || !allowedReferenceUsages.contains(reference.usage)) {
                assignError(errorMessage,
                            QStringLiteral("视觉参考身份、场次、用途或标题无效，修改未保存。"));
                return false;
            }
            QSet<QString> linkedShots;
            for (const QString& shotId : reference.shotIds) {
                if (!episodeShotIds.contains(shotId) || linkedShots.contains(shotId)) {
                    assignError(errorMessage,
                                QStringLiteral("视觉参考关联的镜头无效，修改未保存。"));
                    return false;
                }
                linkedShots.insert(shotId);
            }
            QSet<QString> linkedBibleItems;
            for (const QString& itemId : reference.bibleItemIds) {
                if (!bibleItemIds.contains(itemId) || linkedBibleItems.contains(itemId)) {
                    assignError(errorMessage,
                                QStringLiteral("视觉参考关联的创作圣经条目无效，修改未保存。"));
                    return false;
                }
                linkedBibleItems.insert(itemId);
            }
            visualReferenceIds.insert(reference.id);
            episodeReferenceIds.insert(reference.id);
        }
        QSet<QString> episodeVersionIds;
        for (const ScriptVersionDraft& version : episode.scriptVersions) {
            QSet<int> versionBlockPositions;
            if (QUuid::fromString(version.id).isNull()
                || scriptVersionIds.contains(version.id)
                || version.language.trimmed().isEmpty()
                || !scriptcatalog::isVersionType(version.versionType)
                || !scriptcatalog::isVersionStatus(version.contentStatus)
                || version.blocks.isEmpty()) {
                assignError(errorMessage, QStringLiteral("剧本版本身份、语言或状态无效，修改未保存。"));
                return false;
            }
            for (const ScriptBlockDraft& block : version.blocks) {
                if (QUuid::fromString(block.id).isNull()
                    || !scriptcatalog::isBlockType(block.blockType)
                    || block.sortOrder < 0 || versionBlockPositions.contains(block.sortOrder)
                    || (!block.sceneId.isEmpty() && !episodeSceneIds.contains(block.sceneId))
                    || (block.contentStatus != QStringLiteral("draft")
                        && block.contentStatus != QStringLiteral("confirmed")
                        && block.contentStatus != QStringLiteral("suggestion"))) {
                    assignError(errorMessage,
                                QStringLiteral("剧本版本段落或场次关联无效，修改未保存。"));
                    return false;
                }
                versionBlockPositions.insert(block.sortOrder);
            }
            scriptVersionIds.insert(version.id);
            episodeVersionIds.insert(version.id);
        }
        for (const ScriptVersionDraft& version : episode.scriptVersions) {
            if (!version.sourceVersionId.isEmpty()
                && !episodeVersionIds.contains(version.sourceVersionId)) {
                assignError(errorMessage,
                            QStringLiteral("剧本版本引用的来源不存在，修改未保存。"));
                return false;
            }
        }

    }

    if (!validateAiVideoTaskRecords(draft.aiGenerationTasks, draft.mediaAssets,
                                    draft.episodes, errorMessage)) {
        return false;
    }

    ProjectDraft previousDraft;
    if (!validateVoiceAuthorizations(draft, errorMessage)) return false;
    if (!validateVoiceProfiles(draft, errorMessage)) return false;
    if (!validateDialogueLines(draft, errorMessage)) return false;
    if (!validateSubtitleTracks(draft, errorMessage)) return false;
    if (!validateProjectEditSequences(draft, errorMessage)) return false;
    if (!validateDialogueAudio(draft, errorMessage) || !validateSoundCues(draft, errorMessage)) return false;
    if (!loadDraft(&previousDraft, errorMessage)) {
        return false;
    }
    const QList<StoryImpactDraft> newStoryImpacts =
        StoryImpactAnalyzer::analyzeBibleChanges(previousDraft, draft);

    if (!m_database.transaction()) {
        assignError(errorMessage,
                    databaseFailure(QStringLiteral("无法开始保存作品"), m_database.lastError()));
        return false;
    }

    const auto rollback = [&]() {
        if (!m_database.rollback() && errorMessage != nullptr) {
            *errorMessage += QStringLiteral("；同时回滚失败：")
                             + m_database.lastError().text();
        }
    };
    {
        QSqlQuery briefQuery(m_database);
        briefQuery.prepare(QStringLiteral(
            "UPDATE creative_brief SET description=?, genre=?, theme=?, target_audience=?, "
            "tone=?, target_duration=?, language=?, platform_direction=?, required_elements=?, "
            "forbidden_elements=?, story_development_json=? WHERE singleton=1"));
        briefQuery.addBindValue(draft.brief.description);
        briefQuery.addBindValue(draft.brief.genre);
        briefQuery.addBindValue(draft.brief.theme);
        briefQuery.addBindValue(draft.brief.targetAudience);
        briefQuery.addBindValue(draft.brief.tone);
        briefQuery.addBindValue(draft.brief.targetDuration);
        briefQuery.addBindValue(draft.brief.language);
        briefQuery.addBindValue(draft.brief.platformDirection);
        briefQuery.addBindValue(draft.brief.requiredElements);
        briefQuery.addBindValue(draft.brief.forbiddenElements);
        briefQuery.addBindValue(storyDevelopmentJson(draft.brief));
        if (!briefQuery.exec() || briefQuery.numRowsAffected() != 1) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法保存创作简报"),
                                        briefQuery.lastError()));
            rollback();
            return false;
        }
    }
    {
        QSqlQuery statusQuery(m_database);
        statusQuery.prepare(QStringLiteral(
            "UPDATE project_info SET content_status=? WHERE singleton=1"));
        statusQuery.addBindValue(draft.contentStatus);
        if (!statusQuery.exec() || statusQuery.numRowsAffected() != 1) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法保存作品确认状态"),
                                        statusQuery.lastError()));
            rollback();
            return false;
        }
    }

    QStringList episodePlaceholders;
    for (qsizetype i = 0; i < draft.episodes.size(); ++i) {
        episodePlaceholders.append(QStringLiteral("?"));
    }
    // 合集保留被并入集的历史并注明原身份；与正文保存同事务，失败一起回滚。
    for (auto it = mergedEpisodes.cbegin(); it != mergedEpisodes.cend(); ++it) {
        const auto exists = [](const ProjectDraft& value, const QString& id) {
            return std::any_of(value.episodes.cbegin(), value.episodes.cend(), [&](const auto& episode) { return episode.id == id; });
        };
        if (!exists(previousDraft, it.key()) || exists(draft, it.key()) || !exists(draft, it.value())) {
            assignError(errorMessage, QStringLiteral("合并剧集历史的来源或目标无效。")); rollback(); return false;
        }
        QSqlQuery transferHistory(m_database);
        transferHistory.prepare(QStringLiteral("UPDATE content_history SET scope_id=?, summary=? || summary "
            "WHERE scope_type='episode' AND scope_id=?"));
        transferHistory.addBindValue(it.value());
        transferHistory.addBindValue(QStringLiteral("并入集 %1 的原记录：").arg(it.key()));
        transferHistory.addBindValue(it.key());
        if (!transferHistory.exec()) {
            assignError(errorMessage, QStringLiteral("无法保留被合并剧集的历史。")); rollback(); return false;
        }
    }
    QSqlQuery removeEpisodeHistory(m_database);
    removeEpisodeHistory.prepare(QStringLiteral(
        "DELETE FROM content_history WHERE scope_type='episode' AND scope_id NOT IN (")
                                 + episodePlaceholders.join(QLatin1Char(',')) + QLatin1Char(')'));
    for (const EpisodeDraft& episode : draft.episodes) {
        removeEpisodeHistory.addBindValue(episode.id);
    }
    if (!removeEpisodeHistory.exec()) {
        assignError(errorMessage,
                    databaseFailure(QStringLiteral("无法更新已移除剧集的历史记录"),
                                    removeEpisodeHistory.lastError()));
        rollback();
        return false;
    }
    QSqlQuery removeEpisodes(m_database);
    removeEpisodes.prepare(QStringLiteral("DELETE FROM episodes WHERE episode_id NOT IN (")
                           + episodePlaceholders.join(QLatin1Char(',')) + QLatin1Char(')'));
    for (const EpisodeDraft& episode : draft.episodes) {
        removeEpisodes.addBindValue(episode.id);
    }
    if (!removeEpisodes.exec()) {
        assignError(errorMessage,
                    databaseFailure(QStringLiteral("无法更新剧集列表"),
                                    removeEpisodes.lastError()));
        rollback();
        return false;
    }

    if (draft.bibleItems.isEmpty()) {
        QSqlQuery removeBibleItems(m_database);
        if (!removeBibleItems.exec(QStringLiteral("DELETE FROM bible_items"))) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法更新创作圣经"),
                                        removeBibleItems.lastError()));
            rollback();
            return false;
        }
    } else {
        QStringList bibleItemPlaceholders;
        for (qsizetype index = 0; index < draft.bibleItems.size(); ++index) {
            bibleItemPlaceholders.append(QStringLiteral("?"));
        }
        QSqlQuery removeBibleItems(m_database);
        removeBibleItems.prepare(QStringLiteral("DELETE FROM bible_items WHERE item_id NOT IN (")
                                 + bibleItemPlaceholders.join(QLatin1Char(','))
                                 + QLatin1Char(')'));
        for (const BibleItemDraft& item : draft.bibleItems) {
            removeBibleItems.addBindValue(item.id);
        }
        if (!removeBibleItems.exec()) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法更新创作圣经"),
                                        removeBibleItems.lastError()));
            rollback();
            return false;
        }
    }

    const QString timestamp = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    for (const MediaAssetDraft& asset : draft.mediaAssets) {
        QSqlQuery assetQuery(m_database);
        assetQuery.prepare(QStringLiteral(
            "INSERT INTO media_assets(asset_id, media_type, source_name, relative_path, format, "
            "sha256, file_size, source_type, rights_status, created_at) "
            "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
            "ON CONFLICT(asset_id) DO UPDATE SET media_type=excluded.media_type, "
            "source_name=excluded.source_name, relative_path=excluded.relative_path, "
            "format=excluded.format, sha256=excluded.sha256, file_size=excluded.file_size, "
            "source_type=excluded.source_type, rights_status=excluded.rights_status"));
        assetQuery.addBindValue(asset.id);
        assetQuery.addBindValue(asset.mediaType);
        assetQuery.addBindValue(asset.sourceName);
        assetQuery.addBindValue(asset.relativePath);
        assetQuery.addBindValue(asset.format);
        assetQuery.addBindValue(asset.sha256);
        assetQuery.addBindValue(asset.fileSize);
        assetQuery.addBindValue(asset.sourceType);
        assetQuery.addBindValue(asset.rightsStatus);
        assetQuery.addBindValue(asset.createdAt);
        if (!assetQuery.exec()) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法保存作品媒体素材"),
                                        assetQuery.lastError()));
            rollback();
            return false;
        }
    }
    for (const BibleItemDraft& item : draft.bibleItems) {
        QSqlQuery bibleItemQuery(m_database);
        bibleItemQuery.prepare(QStringLiteral(
            "INSERT INTO bible_items(item_id, item_type, name, description, content_status, "
            "certainty_status, details_json, references_json, created_at, updated_at) "
            "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
            "ON CONFLICT(item_id) DO UPDATE SET item_type=excluded.item_type, "
            "name=excluded.name, description=excluded.description, "
            "content_status=excluded.content_status, "
            "certainty_status=excluded.certainty_status, details_json=excluded.details_json, "
            "references_json=excluded.references_json, updated_at=excluded.updated_at"));
        bibleItemQuery.addBindValue(item.id);
        bibleItemQuery.addBindValue(item.itemType);
        bibleItemQuery.addBindValue(item.name.trimmed());
        bibleItemQuery.addBindValue(item.description);
        bibleItemQuery.addBindValue(item.contentStatus);
        bibleItemQuery.addBindValue(item.certaintyStatus);
        bibleItemQuery.addBindValue(jsonText(QJsonObject::fromVariantMap(item.details)));
        QJsonArray referenceArray;
        for (const BibleItemDraft::Reference& reference : item.references) {
            referenceArray.append(QJsonObject{
                {QStringLiteral("source"), reference.source},
                {QStringLiteral("purpose"), reference.purpose}
            });
        }
        bibleItemQuery.addBindValue(QString::fromUtf8(
            QJsonDocument(referenceArray).toJson(QJsonDocument::Compact)));
        bibleItemQuery.addBindValue(timestamp);
        bibleItemQuery.addBindValue(timestamp);
        if (!bibleItemQuery.exec()) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法保存全剧角色或地点"),
                                        bibleItemQuery.lastError()));
            rollback();
            return false;
        }
    }
    for (const EpisodeDraft& episode : draft.episodes) {
        QSqlQuery episodeQuery(m_database);
        episodeQuery.prepare(QStringLiteral(
            "INSERT INTO episodes(episode_id, title, position, content_status, created_at, "
            "updated_at) VALUES(?, ?, ?, ?, ?, ?) ON CONFLICT(episode_id) DO UPDATE SET "
            "title=excluded.title, position=excluded.position, "
            "content_status=excluded.content_status, updated_at=excluded.updated_at"));
        episodeQuery.addBindValue(episode.id);
        episodeQuery.addBindValue(episode.title.trimmed());
        episodeQuery.addBindValue(episode.sortOrder);
        episodeQuery.addBindValue(episode.contentStatus);
        episodeQuery.addBindValue(timestamp);
        episodeQuery.addBindValue(timestamp);
        if (!episodeQuery.exec()) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法保存剧集信息"),
                                        episodeQuery.lastError()));
            rollback();
            return false;
        }

        QSqlQuery episodeBriefQuery(m_database);
        episodeBriefQuery.prepare(QStringLiteral(
            "INSERT INTO episode_brief(episode_id, description, genre, theme, target_audience, "
            "tone, target_duration, language, platform_direction, required_elements, "
            "forbidden_elements, story_development_json) "
            "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
            "ON CONFLICT(episode_id) DO UPDATE SET description=excluded.description, "
            "genre=excluded.genre, theme=excluded.theme, "
            "target_audience=excluded.target_audience, tone=excluded.tone, "
            "target_duration=excluded.target_duration, language=excluded.language, "
            "platform_direction=excluded.platform_direction, "
            "required_elements=excluded.required_elements, "
            "forbidden_elements=excluded.forbidden_elements, "
            "story_development_json=excluded.story_development_json"));
        episodeBriefQuery.addBindValue(episode.id);
        episodeBriefQuery.addBindValue(episode.brief.description);
        episodeBriefQuery.addBindValue(episode.brief.genre);
        episodeBriefQuery.addBindValue(episode.brief.theme);
        episodeBriefQuery.addBindValue(episode.brief.targetAudience);
        episodeBriefQuery.addBindValue(episode.brief.tone);
        episodeBriefQuery.addBindValue(episode.brief.targetDuration);
        episodeBriefQuery.addBindValue(episode.brief.language);
        episodeBriefQuery.addBindValue(episode.brief.platformDirection);
        episodeBriefQuery.addBindValue(episode.brief.requiredElements);
        episodeBriefQuery.addBindValue(episode.brief.forbiddenElements);
        episodeBriefQuery.addBindValue(storyDevelopmentJson(episode.brief));
        if (!episodeBriefQuery.exec()) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法保存剧集创作简报"),
                                        episodeBriefQuery.lastError()));
            rollback();
            return false;
        }

        QSqlQuery scriptQuery(m_database);
        scriptQuery.prepare(QStringLiteral(
            "INSERT INTO episode_script_draft(episode_id, content) VALUES(?, ?) "
            "ON CONFLICT(episode_id) DO UPDATE SET content=excluded.content"));
        scriptQuery.addBindValue(episode.id);
        scriptQuery.addBindValue(episode.scriptText);
        if (!scriptQuery.exec()) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法保存剧集剧本草稿"),
                                        scriptQuery.lastError()));
            rollback();
            return false;
        }

        if (episode.bibleItemIds.isEmpty()) {
            QSqlQuery removeReferences(m_database);
            removeReferences.prepare(QStringLiteral(
                "DELETE FROM episode_bible_items WHERE episode_id=?"));
            removeReferences.addBindValue(episode.id);
            if (!removeReferences.exec()) {
                assignError(errorMessage,
                            databaseFailure(QStringLiteral("无法更新剧集设定引用"),
                                            removeReferences.lastError()));
                rollback();
                return false;
            }
        } else {
            QStringList referencePlaceholders;
            for (qsizetype index = 0; index < episode.bibleItemIds.size(); ++index) {
                referencePlaceholders.append(QStringLiteral("?"));
            }
            QSqlQuery removeReferences(m_database);
            removeReferences.prepare(QStringLiteral(
                "DELETE FROM episode_bible_items WHERE episode_id=? AND item_id NOT IN (")
                                         + referencePlaceholders.join(QLatin1Char(','))
                                         + QLatin1Char(')'));
            removeReferences.addBindValue(episode.id);
            for (const QString& itemId : episode.bibleItemIds) {
                removeReferences.addBindValue(itemId);
            }
            if (!removeReferences.exec()) {
                assignError(errorMessage,
                            databaseFailure(QStringLiteral("无法更新剧集设定引用"),
                                            removeReferences.lastError()));
                rollback();
                return false;
            }
        }
        for (const QString& itemId : episode.bibleItemIds) {
            QSqlQuery referenceQuery(m_database);
            referenceQuery.prepare(QStringLiteral(
                "INSERT INTO episode_bible_items(episode_id, item_id, created_at) "
                "VALUES(?, ?, ?) ON CONFLICT(episode_id, item_id) DO NOTHING"));
            referenceQuery.addBindValue(episode.id);
            referenceQuery.addBindValue(itemId);
            referenceQuery.addBindValue(timestamp);
            if (!referenceQuery.exec()) {
                assignError(errorMessage,
                            databaseFailure(QStringLiteral("无法保存剧集设定引用"),
                                            referenceQuery.lastError()));
                rollback();
                return false;
            }
        }

        QStringList scenePlaceholders;
        for (qsizetype index = 0; index < episode.scenes.size(); ++index) {
            scenePlaceholders.append(QStringLiteral("?"));
        }
        QSqlQuery removeScenes(m_database);
        if (episode.scenes.isEmpty()) {
            removeScenes.prepare(QStringLiteral("DELETE FROM scenes WHERE episode_id=?"));
            removeScenes.addBindValue(episode.id);
        } else {
            removeScenes.prepare(QStringLiteral(
                "DELETE FROM scenes WHERE episode_id=? AND scene_id NOT IN (")
                                  + scenePlaceholders.join(QLatin1Char(',')) + QLatin1Char(')'));
            removeScenes.addBindValue(episode.id);
            for (const SceneDraft& scene : episode.scenes) {
                removeScenes.addBindValue(scene.id);
            }
        }
        if (!removeScenes.exec()) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法更新场次结构"),
                                        removeScenes.lastError()));
            rollback();
            return false;
        }

        for (const SceneDraft& scene : episode.scenes) {
            QSqlQuery sceneQuery(m_database);
            sceneQuery.prepare(QStringLiteral(
                "INSERT INTO scenes(scene_id, episode_id, position, title, goal, conflict_or_turn, "
                "target_duration_seconds, content_status, breakdown_json) "
                "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?) ON CONFLICT(scene_id) DO UPDATE SET "
                "episode_id=excluded.episode_id, position=excluded.position, "
                "title=excluded.title, goal=excluded.goal, "
                "conflict_or_turn=excluded.conflict_or_turn, "
                "target_duration_seconds=excluded.target_duration_seconds, "
                "content_status=excluded.content_status, breakdown_json=excluded.breakdown_json"));
            sceneQuery.addBindValue(scene.id);
            sceneQuery.addBindValue(episode.id);
            sceneQuery.addBindValue(scene.sortOrder);
            sceneQuery.addBindValue(scene.title);
            sceneQuery.addBindValue(scene.goal);
            sceneQuery.addBindValue(scene.conflictOrTurn);
            sceneQuery.addBindValue(scene.targetDurationSeconds);
            sceneQuery.addBindValue(scene.contentStatus);
            sceneQuery.addBindValue(jsonText(sceneBreakdownToJson(scene.breakdown)));
            if (!sceneQuery.exec()) {
                assignError(errorMessage,
                            databaseFailure(QStringLiteral("无法保存场次身份"),
                                            sceneQuery.lastError()));
                rollback();
                return false;
            }
            if (!saveSceneReferences(m_database, scene.id, scene.bibleItemIds, errorMessage)) {
                rollback();
                return false;
            }
        }

        QSqlQuery removeBlocks(m_database);
        QStringList blockPlaceholders;
        for (qsizetype index = 0; index < episode.scriptBlocks.size(); ++index) {
            blockPlaceholders.append(QStringLiteral("?"));
        }
        if (episode.scriptBlocks.isEmpty()) {
            removeBlocks.prepare(QStringLiteral("DELETE FROM script_blocks WHERE episode_id=?"));
            removeBlocks.addBindValue(episode.id);
        } else {
            removeBlocks.prepare(QStringLiteral(
                "DELETE FROM script_blocks WHERE episode_id=? AND block_id NOT IN (")
                                  + blockPlaceholders.join(QLatin1Char(',')) + QLatin1Char(')'));
            removeBlocks.addBindValue(episode.id);
            for (const ScriptBlockDraft& block : episode.scriptBlocks) {
                removeBlocks.addBindValue(block.id);
            }
        }
        if (!removeBlocks.exec()) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法更新剧本段落列表"),
                                        removeBlocks.lastError()));
            rollback();
            return false;
        }
        for (const ScriptBlockDraft& block : episode.scriptBlocks) {
            QSqlQuery blockQuery(m_database);
            blockQuery.prepare(QStringLiteral(
                "INSERT INTO script_blocks(block_id, episode_id, scene_id, position, block_type, "
                "content, content_status, created_at, updated_at) "
                "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?) ON CONFLICT(block_id) DO UPDATE SET "
                "episode_id=excluded.episode_id, scene_id=excluded.scene_id, "
                "position=excluded.position, block_type=excluded.block_type, "
                "content=excluded.content, content_status=excluded.content_status, "
                "updated_at=excluded.updated_at"));
            blockQuery.addBindValue(block.id);
            blockQuery.addBindValue(episode.id);
            blockQuery.addBindValue(block.sceneId.isEmpty() ? QVariant() : QVariant(block.sceneId));
            blockQuery.addBindValue(block.sortOrder);
            blockQuery.addBindValue(block.blockType);
            blockQuery.addBindValue(block.text);
            blockQuery.addBindValue(block.contentStatus);
            blockQuery.addBindValue(timestamp);
            blockQuery.addBindValue(timestamp);
            if (!blockQuery.exec()) {
                assignError(errorMessage,
                            databaseFailure(QStringLiteral("无法保存结构化剧本段落"),
                                            blockQuery.lastError()));
                rollback();
                return false;
            }
        }

        QStringList shotPlaceholders;
        for (qsizetype index = 0; index < episode.shots.size(); ++index) {
            shotPlaceholders.append(QStringLiteral("?"));
        }
        QSqlQuery removeShots(m_database);
        if (episode.shots.isEmpty()) {
            removeShots.prepare(QStringLiteral("DELETE FROM shots WHERE episode_id=?"));
            removeShots.addBindValue(episode.id);
        } else {
            removeShots.prepare(QStringLiteral(
                "DELETE FROM shots WHERE episode_id=? AND shot_id NOT IN (")
                                 + shotPlaceholders.join(QLatin1Char(',')) + QLatin1Char(')'));
            removeShots.addBindValue(episode.id);
            for (const ShotDraft& shot : episode.shots) {
                removeShots.addBindValue(shot.id);
            }
        }
        if (!removeShots.exec()) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法更新镜头列表"),
                                        removeShots.lastError()));
            rollback();
            return false;
        }
        for (const ShotDraft& shot : episode.shots) {
            QSqlQuery shotQuery(m_database);
            shotQuery.prepare(QStringLiteral(
                "INSERT INTO shots(shot_id, episode_id, scene_id, position, title, description, "
                "content_status, design_json, workflow_status, design_candidates_json) "
                "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
                "ON CONFLICT(shot_id) DO UPDATE SET episode_id=excluded.episode_id, "
                "scene_id=excluded.scene_id, position=excluded.position, title=excluded.title, "
                "description=excluded.description, content_status=excluded.content_status, "
                "design_json=excluded.design_json, workflow_status=excluded.workflow_status, "
                "design_candidates_json=excluded.design_candidates_json"));
            shotQuery.addBindValue(shot.id);
            shotQuery.addBindValue(episode.id);
            shotQuery.addBindValue(shot.sceneId);
            shotQuery.addBindValue(shot.sortOrder);
            shotQuery.addBindValue(shot.title);
            shotQuery.addBindValue(shot.description);
            shotQuery.addBindValue(shot.contentStatus);
            shotQuery.addBindValue(jsonText(shotDesignToJson(shot.design)));
            shotQuery.addBindValue(shot.workflowStatus);
            shotQuery.addBindValue(QString::fromUtf8(QJsonDocument(
                shotDesignCandidatesToJson(shot.designCandidates)).toJson(QJsonDocument::Compact)));
            if (!shotQuery.exec()) {
                assignError(errorMessage,
                            databaseFailure(QStringLiteral("无法保存镜头"),
                                            shotQuery.lastError()));
                rollback();
                return false;
            }
            for (const QString& table : {QStringLiteral("shot_script_blocks"),
                                         QStringLiteral("shot_bible_items"),
                                         QStringLiteral("shot_media_assets")}) {
                QSqlQuery clearRelations(m_database);
                clearRelations.prepare(QStringLiteral("DELETE FROM ") + table
                                       + QStringLiteral(" WHERE shot_id=?"));
                clearRelations.addBindValue(shot.id);
                if (!clearRelations.exec()) {
                    assignError(errorMessage,
                                databaseFailure(QStringLiteral("无法更新镜头关联"),
                                                clearRelations.lastError()));
                    rollback();
                    return false;
                }
            }
            for (const QString& blockId : shot.scriptBlockIds) {
                QSqlQuery relation(m_database);
                relation.prepare(QStringLiteral(
                    "INSERT INTO shot_script_blocks(shot_id, block_id) VALUES(?, ?)"));
                relation.addBindValue(shot.id);
                relation.addBindValue(blockId);
                if (!relation.exec()) {
                    assignError(errorMessage,
                                databaseFailure(QStringLiteral("无法保存镜头的剧本关联"),
                                                relation.lastError()));
                    rollback();
                    return false;
                }
            }
            for (const QString& itemId : shot.bibleItemIds) {
                QSqlQuery relation(m_database);
                relation.prepare(QStringLiteral(
                    "INSERT INTO shot_bible_items(shot_id, item_id) VALUES(?, ?)"));
                relation.addBindValue(shot.id);
                relation.addBindValue(itemId);
                if (!relation.exec()) {
                    assignError(errorMessage,
                                databaseFailure(QStringLiteral("无法保存镜头的设定关联"),
                                                relation.lastError()));
                    rollback();
                    return false;
                }
            }
            for (const ShotMediaLinkDraft& link : shot.mediaAssets) {
                QSqlQuery relation(m_database);
                relation.prepare(QStringLiteral(
                    "INSERT INTO shot_media_assets(shot_id, asset_id, usage, position) "
                    "VALUES(?, ?, ?, ?)"));
                relation.addBindValue(shot.id);
                relation.addBindValue(link.assetId);
                relation.addBindValue(link.usage);
                relation.addBindValue(link.sortOrder);
                if (!relation.exec()) {
                    assignError(errorMessage,
                                databaseFailure(QStringLiteral("无法保存镜头媒体素材关联"),
                                                relation.lastError()));
                    rollback();
                    return false;
                }
            }
        }

        QStringList referencePlaceholders;
        for (qsizetype index = 0; index < episode.visualReferences.size(); ++index) {
            referencePlaceholders.append(QStringLiteral("?"));
        }
        QSqlQuery removeVisualReferences(m_database);
        if (episode.visualReferences.isEmpty()) {
            removeVisualReferences.prepare(QStringLiteral(
                "DELETE FROM visual_references WHERE episode_id=?"));
            removeVisualReferences.addBindValue(episode.id);
        } else {
            removeVisualReferences.prepare(QStringLiteral(
                "DELETE FROM visual_references WHERE episode_id=? AND reference_id NOT IN (")
                + referencePlaceholders.join(QLatin1Char(',')) + QLatin1Char(')'));
            removeVisualReferences.addBindValue(episode.id);
            for (const VisualReferenceDraft& reference : episode.visualReferences) {
                removeVisualReferences.addBindValue(reference.id);
            }
        }
        if (!removeVisualReferences.exec()) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法更新视觉参考列表"),
                                        removeVisualReferences.lastError()));
            rollback();
            return false;
        }
        for (const VisualReferenceDraft& reference : episode.visualReferences) {
            QSqlQuery referenceQuery(m_database);
            referenceQuery.prepare(QStringLiteral(
                "INSERT INTO visual_references(reference_id, episode_id, title, description, "
                "usage, scene_id, created_at, updated_at, assets_json) VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?) "
                "ON CONFLICT(reference_id) DO UPDATE SET episode_id=excluded.episode_id, "
                "title=excluded.title, description=excluded.description, usage=excluded.usage, "
                "scene_id=excluded.scene_id, updated_at=excluded.updated_at, assets_json=excluded.assets_json"));
            referenceQuery.addBindValue(reference.id);
            referenceQuery.addBindValue(episode.id);
            referenceQuery.addBindValue(reference.title);
            referenceQuery.addBindValue(reference.description);
            referenceQuery.addBindValue(reference.usage);
            referenceQuery.addBindValue(reference.sceneId);
            referenceQuery.addBindValue(timestamp);
            referenceQuery.addBindValue(timestamp);
            referenceQuery.addBindValue(QString::fromUtf8(QJsonDocument(QJsonArray::fromVariantList(reference.assets)).toJson(QJsonDocument::Compact)));
            if (!referenceQuery.exec()) {
                assignError(errorMessage,
                            databaseFailure(QStringLiteral("无法保存视觉参考"),
                                            referenceQuery.lastError()));
                rollback();
                return false;
            }
            for (const QString& table : {QStringLiteral("visual_reference_shots"),
                                         QStringLiteral("visual_reference_bible_items")}) {
                QSqlQuery clearRelations(m_database);
                clearRelations.prepare(QStringLiteral("DELETE FROM ") + table
                                       + QStringLiteral(" WHERE reference_id=?"));
                clearRelations.addBindValue(reference.id);
                if (!clearRelations.exec()) {
                    assignError(errorMessage,
                                databaseFailure(QStringLiteral("无法更新视觉参考关联"),
                                                clearRelations.lastError()));
                    rollback();
                    return false;
                }
            }
            for (const QString& shotId : reference.shotIds) {
                QSqlQuery relation(m_database);
                relation.prepare(QStringLiteral(
                    "INSERT INTO visual_reference_shots(reference_id, shot_id) VALUES(?, ?)"));
                relation.addBindValue(reference.id);
                relation.addBindValue(shotId);
                if (!relation.exec()) {
                    assignError(errorMessage,
                                databaseFailure(QStringLiteral("无法保存视觉参考的镜头关联"),
                                                relation.lastError()));
                    rollback();
                    return false;
                }
            }
            for (const QString& itemId : reference.bibleItemIds) {
                QSqlQuery relation(m_database);
                relation.prepare(QStringLiteral(
                    "INSERT INTO visual_reference_bible_items(reference_id, item_id) "
                    "VALUES(?, ?)"));
                relation.addBindValue(reference.id);
                relation.addBindValue(itemId);
                if (!relation.exec()) {
                    assignError(errorMessage,
                                databaseFailure(QStringLiteral("无法保存视觉参考的设定关联"),
                                                relation.lastError()));
                    rollback();
                    return false;
                }
            }
        }

        QStringList versionPlaceholders;
        for (qsizetype index = 0; index < episode.scriptVersions.size(); ++index) {
            versionPlaceholders.append(QStringLiteral("?"));
        }
        QSqlQuery removeVersions(m_database);
        if (episode.scriptVersions.isEmpty()) {
            removeVersions.prepare(QStringLiteral(
                "DELETE FROM script_versions WHERE episode_id=?"));
            removeVersions.addBindValue(episode.id);
        } else {
            removeVersions.prepare(QStringLiteral(
                "DELETE FROM script_versions WHERE episode_id=? AND version_id NOT IN (")
                                    + versionPlaceholders.join(QLatin1Char(',')) + QLatin1Char(')'));
            removeVersions.addBindValue(episode.id);
            for (const ScriptVersionDraft& version : episode.scriptVersions) {
                removeVersions.addBindValue(version.id);
            }
        }
        if (!removeVersions.exec()) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法更新剧本版本列表"),
                                        removeVersions.lastError()));
            rollback();
            return false;
        }
        for (const ScriptVersionDraft& version : episode.scriptVersions) {
            QSqlQuery versionQuery(m_database);
            versionQuery.prepare(QStringLiteral(
                "INSERT INTO script_versions(version_id, episode_id, language, version_type, "
                "content_status, source_version_id, script_blocks_json, created_at, updated_at) "
                "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?) ON CONFLICT(version_id) DO UPDATE SET "
                "episode_id=excluded.episode_id, language=excluded.language, "
                "version_type=excluded.version_type, content_status=excluded.content_status, "
                "source_version_id=excluded.source_version_id, "
                "script_blocks_json=excluded.script_blocks_json, updated_at=excluded.updated_at"));
            versionQuery.addBindValue(version.id);
            versionQuery.addBindValue(episode.id);
            versionQuery.addBindValue(version.language);
            versionQuery.addBindValue(version.versionType);
            versionQuery.addBindValue(version.contentStatus);
            versionQuery.addBindValue(version.sourceVersionId.isEmpty()
                                          ? QVariant() : QVariant(version.sourceVersionId));
            versionQuery.addBindValue(scriptBlocksJson(version.blocks));
            versionQuery.addBindValue(timestamp);
            versionQuery.addBindValue(timestamp);
            if (!versionQuery.exec()) {
                assignError(errorMessage,
                            databaseFailure(QStringLiteral("无法保存剧本版本"),
                                            versionQuery.lastError()));
                rollback();
                return false;
            }
        }
    }

    const QString revisionTime = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    if (!recordTrustGeneration(m_database, m_currentProject, previousDraft, draft, errorMessage)) { rollback(); return false; }
    const auto insertHistory = [&](const QString& scopeType,
                                   const QString& scopeId,
                                   const QString& summary,
                                   const QJsonObject& snapshot) {
        QSqlQuery query(m_database);
        query.prepare(QStringLiteral(
            "INSERT INTO content_history(revision_id, scope_type, scope_id, created_at, "
            "summary, snapshot_json) VALUES(?, ?, ?, ?, ?, ?)"));
        query.addBindValue(QUuid::createUuid().toString(QUuid::WithoutBraces));
        query.addBindValue(scopeType);
        query.addBindValue(scopeId);
        query.addBindValue(revisionTime);
        query.addBindValue(summary);
        query.addBindValue(jsonText(snapshot));
        if (query.exec()) {
            return true;
        }
        assignError(errorMessage,
                    databaseFailure(QStringLiteral("无法记录修改历史"), query.lastError()));
        return false;
    };
    const QJsonObject oldProjectSnapshot = projectSnapshot(previousDraft, errorMessage);
    const QJsonObject newProjectSnapshot = projectSnapshot(draft, errorMessage);
    if (oldProjectSnapshot.isEmpty() || newProjectSnapshot.isEmpty()) { rollback(); return false; }
    if (oldProjectSnapshot != newProjectSnapshot) {
        const bool briefChanged = oldProjectSnapshot.value(QStringLiteral("brief"))
                                  != newProjectSnapshot.value(QStringLiteral("brief"));
        const bool bibleChanged = oldProjectSnapshot.value(QStringLiteral("bibleItems"))
                                  != newProjectSnapshot.value(QStringLiteral("bibleItems"));
        const bool voiceChanged = oldProjectSnapshot.value(QStringLiteral("voiceProfiles"))
                                  != newProjectSnapshot.value(QStringLiteral("voiceProfiles"));
        const bool authorizationChanged = oldProjectSnapshot.value(QStringLiteral("voiceAuthorizations")) != newProjectSnapshot.value(QStringLiteral("voiceAuthorizations"));
        const bool subtitleChanged = oldProjectSnapshot.value(QStringLiteral("subtitleTracks")) != newProjectSnapshot.value(QStringLiteral("subtitleTracks"));
        const bool sequenceChanged = oldProjectSnapshot.value(QStringLiteral("editSequences")) != newProjectSnapshot.value(QStringLiteral("editSequences"));
        const bool soundChanged = oldProjectSnapshot.value(QStringLiteral("soundCues")) != newProjectSnapshot.value(QStringLiteral("soundCues"));
        const bool dialogueChanged = oldProjectSnapshot.value(QStringLiteral("dialogueLines"))
                                     != newProjectSnapshot.value(QStringLiteral("dialogueLines"));
        if (!insertHistory(QStringLiteral("project"), m_currentProject.id,
                           briefChanged ? QStringLiteral("作品创作简报已更新")
                           : bibleChanged ? QStringLiteral("创作圣经已更新")
                           : voiceChanged ? QStringLiteral("角色声音设定已更新")
                           : authorizationChanged ? QStringLiteral("声音授权范围或关联已更新")
                           : subtitleChanged ? QStringLiteral("字幕轨与对白对应关系已更新")
                           : sequenceChanged ? QStringLiteral("实际剪辑序列版本已更新")
                           : soundChanged ? QStringLiteral("音乐与音效已更新")
                           : dialogueChanged ? QStringLiteral("逐句对白已更新")
                                          : QStringLiteral("剧集结构已更新"),
                           newProjectSnapshot)) {
            rollback();
            return false;
        }
    }

    QHash<QString, BibleItemDraft> oldBibleItems;
    QHash<QString, BibleItemDraft> newBibleItems;
    for (const BibleItemDraft& item : previousDraft.bibleItems) {
        oldBibleItems.insert(item.id, item);
    }
    for (const BibleItemDraft& item : draft.bibleItems) {
        newBibleItems.insert(item.id, item);
    }
    for (auto previous = oldBibleItems.cbegin(); previous != oldBibleItems.cend(); ++previous) {
        const auto current = newBibleItems.constFind(previous.key());
        if (current != newBibleItems.cend()
            && bibleItemSnapshot(*current) == bibleItemSnapshot(previous.value())) {
            continue;
        }
        QJsonObject snapshot = bibleItemSnapshot(previous.value());
        const QString summary = current == newBibleItems.cend()
                                    ? QStringLiteral("创作圣经设定已删除")
                                : current->certaintyStatus != previous->certaintyStatus
                                    ? QStringLiteral("创作圣经设定状态已调整")
                                    : QStringLiteral("创作圣经设定已更新");
        if (current != newBibleItems.cend()) {
            snapshot = bibleItemSnapshot(*current);
        } else {
            snapshot.insert(QStringLiteral("deleted"), true);
        }
        if (!insertHistory(QStringLiteral("bible_item"), previous.key(), summary, snapshot)) {
            rollback();
            return false;
        }
    }
    for (auto current = newBibleItems.cbegin(); current != newBibleItems.cend(); ++current) {
        if (oldBibleItems.contains(current.key())) {
            continue;
        }
        if (!insertHistory(QStringLiteral("bible_item"), current.key(),
                           QStringLiteral("创作圣经设定已创建"),
                           bibleItemSnapshot(current.value()))) {
            rollback();
            return false;
        }
    }

    QHash<QString, SceneDraft> oldScenes;
    QHash<QString, SceneDraft> newScenes;
    QHash<QString, ScriptBlockDraft> oldScriptBlocks;
    QHash<QString, ScriptBlockDraft> newScriptBlocks;
    for (const EpisodeDraft& episode : previousDraft.episodes) {
        for (const SceneDraft& scene : episode.scenes) {
            oldScenes.insert(scene.id, scene);
        }
        for (const ScriptBlockDraft& block : episode.scriptBlocks) {
            oldScriptBlocks.insert(block.id, block);
        }
    }
    for (const EpisodeDraft& episode : draft.episodes) {
        for (const SceneDraft& scene : episode.scenes) {
            newScenes.insert(scene.id, scene);
        }
        for (const ScriptBlockDraft& block : episode.scriptBlocks) {
            newScriptBlocks.insert(block.id, block);
        }
    }
    for (auto previous = oldScenes.cbegin(); previous != oldScenes.cend(); ++previous) {
        const auto current = newScenes.constFind(previous.key());
        if (current != newScenes.cend()
            && sceneSnapshot(*current) == sceneSnapshot(previous.value())) {
            continue;
        }
        QJsonObject snapshot = current == newScenes.cend()
                                  ? sceneSnapshot(previous.value())
                                  : sceneSnapshot(*current);
        if (current == newScenes.cend()) {
            snapshot.insert(QStringLiteral("deleted"), true);
        }
        if (!insertHistory(QStringLiteral("scene"), previous.key(),
                           current == newScenes.cend() ? QStringLiteral("场次已删除")
                                                       : QStringLiteral("场次已更新"),
                           snapshot)) {
            rollback();
            return false;
        }
    }
    for (auto current = newScenes.cbegin(); current != newScenes.cend(); ++current) {
        if (oldScenes.contains(current.key())) {
            continue;
        }
        if (!insertHistory(QStringLiteral("scene"), current.key(), QStringLiteral("场次已创建"),
                           sceneSnapshot(current.value()))) {
            rollback();
            return false;
        }
    }
    for (auto previous = oldScriptBlocks.cbegin(); previous != oldScriptBlocks.cend(); ++previous) {
        const auto current = newScriptBlocks.constFind(previous.key());
        if (current != newScriptBlocks.cend()
            && scriptBlockSnapshot(*current) == scriptBlockSnapshot(previous.value())) {
            continue;
        }
        QJsonObject snapshot = current == newScriptBlocks.cend()
                                  ? scriptBlockSnapshot(previous.value())
                                  : scriptBlockSnapshot(*current);
        if (current == newScriptBlocks.cend()) {
            snapshot.insert(QStringLiteral("deleted"), true);
        }
        if (!insertHistory(QStringLiteral("script_block"), previous.key(),
                           current == newScriptBlocks.cend()
                               ? QStringLiteral("剧本段落已删除")
                               : QStringLiteral("剧本段落已更新"),
                           snapshot)) {
            rollback();
            return false;
        }
    }
    for (auto current = newScriptBlocks.cbegin(); current != newScriptBlocks.cend(); ++current) {
        if (oldScriptBlocks.contains(current.key())) {
            continue;
        }
        if (!insertHistory(QStringLiteral("script_block"), current.key(),
                           QStringLiteral("剧本段落已创建"),
                           scriptBlockSnapshot(current.value()))) {
            rollback();
            return false;
        }
    }

    QHash<QString, ScriptVersionDraft> oldScriptVersions;
    QHash<QString, ScriptVersionDraft> newScriptVersions;
    for (const EpisodeDraft& episode : previousDraft.episodes) {
        for (const ScriptVersionDraft& version : episode.scriptVersions) {
            oldScriptVersions.insert(version.id, version);
        }
    }
    for (const EpisodeDraft& episode : draft.episodes) {
        for (const ScriptVersionDraft& version : episode.scriptVersions) {
            newScriptVersions.insert(version.id, version);
        }
    }
    for (auto previous = oldScriptVersions.cbegin(); previous != oldScriptVersions.cend();
         ++previous) {
        const auto current = newScriptVersions.constFind(previous.key());
        if (current != newScriptVersions.cend()
            && scriptVersionSnapshot(*current) == scriptVersionSnapshot(previous.value())) {
            continue;
        }
        QJsonObject snapshot = current == newScriptVersions.cend()
                                  ? scriptVersionSnapshot(previous.value())
                                  : scriptVersionSnapshot(*current);
        if (current == newScriptVersions.cend()) {
            snapshot.insert(QStringLiteral("deleted"), true);
        }
        if (!insertHistory(QStringLiteral("script_version"), previous.key(),
                           current == newScriptVersions.cend()
                               ? QStringLiteral("剧本版本已删除")
                               : QStringLiteral("剧本版本已更新"),
                           snapshot)) {
            rollback();
            return false;
        }
    }
    for (auto current = newScriptVersions.cbegin(); current != newScriptVersions.cend();
         ++current) {
        if (oldScriptVersions.contains(current.key())) {
            continue;
        }
        if (!insertHistory(QStringLiteral("script_version"), current.key(),
                           QStringLiteral("剧本版本已创建"),
                           scriptVersionSnapshot(current.value()))) {
            rollback();
            return false;
        }
    }

    QHash<QString, EpisodeDraft> oldEpisodes;
    for (const EpisodeDraft& episode : previousDraft.episodes) {
        oldEpisodes.insert(episode.id, episode);
    }
    for (const EpisodeDraft& episode : draft.episodes) {
        const auto previous = oldEpisodes.constFind(episode.id);
        if (previous != oldEpisodes.cend()
            && episodeSnapshot(*previous) == episodeSnapshot(episode)) {
            continue;
        }
        const QString summary = previous == oldEpisodes.cend()
                                    ? QStringLiteral("已创建剧集")
                                    : QStringLiteral("剧集内容已更新");
        if (!insertHistory(QStringLiteral("episode"), episode.id,
                           summary, episodeSnapshot(episode))) {
            rollback();
            return false;
        }
    }

    for (const StoryImpactDraft& impact : newStoryImpacts) {
        QSqlQuery impactQuery(m_database);
        impactQuery.prepare(QStringLiteral(
            "INSERT INTO story_impact_findings(impact_id, source_item_id, source_item_name, "
            "change_summary, target_type, episode_id, episode_title, scene_id, scene_title, "
            "script_block_id, block_type, shot_id, shot_title, visual_reference_id, "
            "visual_reference_title, evidence, assessment_status, review_status, reason, "
            "created_at, updated_at) VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, "
            "?, 'open', '', ?, ?)"));
        impactQuery.addBindValue(impact.id);
        impactQuery.addBindValue(impact.sourceItemId);
        impactQuery.addBindValue(impact.sourceItemName);
        impactQuery.addBindValue(impact.changeSummary);
        impactQuery.addBindValue(impact.targetType);
        impactQuery.addBindValue(impact.episodeId);
        impactQuery.addBindValue(impact.episodeTitle);
        impactQuery.addBindValue(impact.sceneId);
        impactQuery.addBindValue(impact.sceneTitle);
        impactQuery.addBindValue(impact.scriptBlockId);
        impactQuery.addBindValue(impact.blockType);
        impactQuery.addBindValue(impact.shotId);
        impactQuery.addBindValue(impact.shotTitle);
        impactQuery.addBindValue(impact.visualReferenceId);
        impactQuery.addBindValue(impact.visualReferenceTitle);
        impactQuery.addBindValue(impact.evidence);
        impactQuery.addBindValue(impact.assessmentStatus);
        impactQuery.addBindValue(revisionTime);
        impactQuery.addBindValue(revisionTime);
        if (!impactQuery.exec()) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法记录设定变化影响"),
                                        impactQuery.lastError()));
            rollback();
            return false;
        }
    }

    QSet<QString> currentAiTaskIds;
    QSqlQuery saveAiTaskQuery(m_database);
    saveAiTaskQuery.prepare(QStringLiteral(
        "INSERT INTO ai_generation_tasks(task_id, operation, target_type, target_id, "
        "target_title, service_id, service_name, endpoint, model, status, "
        "context_manifest_json, system_instruction, request_text, candidate_text, "
        "error_category, error_message, usage_json, created_at, updated_at) "
        "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
        "ON CONFLICT(task_id) DO UPDATE SET operation=excluded.operation, "
        "target_type=excluded.target_type, target_id=excluded.target_id, "
        "target_title=excluded.target_title, service_id=excluded.service_id, "
        "service_name=excluded.service_name, endpoint=excluded.endpoint, model=excluded.model, "
        "status=excluded.status, context_manifest_json=excluded.context_manifest_json, "
        "system_instruction=excluded.system_instruction, request_text=excluded.request_text, "
        "candidate_text=excluded.candidate_text, error_category=excluded.error_category, "
        "error_message=excluded.error_message, usage_json=excluded.usage_json, "
        "created_at=excluded.created_at, updated_at=excluded.updated_at"));
    for (const AiGenerationTaskDraft& task : draft.aiGenerationTasks) {
        currentAiTaskIds.insert(task.id);
        saveAiTaskQuery.bindValue(0, task.id);
        saveAiTaskQuery.bindValue(1, task.operation);
        saveAiTaskQuery.bindValue(2, task.targetType);
        saveAiTaskQuery.bindValue(3, task.targetId.isNull()
                                         ? QStringLiteral("") : task.targetId);
        saveAiTaskQuery.bindValue(4, task.targetTitle);
        saveAiTaskQuery.bindValue(5, task.serviceId);
        saveAiTaskQuery.bindValue(6, task.serviceName);
        saveAiTaskQuery.bindValue(7, task.endpoint);
        saveAiTaskQuery.bindValue(8, task.model);
        saveAiTaskQuery.bindValue(9, task.status);
        saveAiTaskQuery.bindValue(10, task.contextManifestJson);
        saveAiTaskQuery.bindValue(11, task.systemInstruction.isNull()
                                          ? QStringLiteral("") : task.systemInstruction);
        saveAiTaskQuery.bindValue(12, task.requestText);
        saveAiTaskQuery.bindValue(13, task.candidateText.isNull()
                                          ? QStringLiteral("") : task.candidateText);
        saveAiTaskQuery.bindValue(14, task.errorCategory.isNull()
                                          ? QStringLiteral("") : task.errorCategory);
        saveAiTaskQuery.bindValue(15, task.errorMessage.isNull()
                                          ? QStringLiteral("") : task.errorMessage);
        saveAiTaskQuery.bindValue(16, jsonText(QJsonObject::fromVariantMap(task.usage)));
        saveAiTaskQuery.bindValue(17, task.createdAt);
        saveAiTaskQuery.bindValue(18, task.updatedAt);
        if (!saveAiTaskQuery.exec()) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法保存 AI 生成任务"),
                                        saveAiTaskQuery.lastError()));
            rollback();
            return false;
        }
        saveAiTaskQuery.finish();
    }
    for (const AiGenerationTaskDraft& oldTask : previousDraft.aiGenerationTasks) {
        if (currentAiTaskIds.contains(oldTask.id)) {
            continue;
        }
        QSqlQuery removeTaskQuery(m_database);
        removeTaskQuery.prepare(QStringLiteral(
            "DELETE FROM ai_generation_tasks WHERE task_id=?"));
        removeTaskQuery.addBindValue(oldTask.id);
        if (!removeTaskQuery.exec()) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法清理已删除的 AI 任务"),
                                        removeTaskQuery.lastError()));
            rollback();
            return false;
        }
    }

    if (!documents::saveImportRecords(m_database, draft.documentImports, errorMessage)) {
        rollback();
        return false;
    }

    auto relocated = mergedTargets;
    for (auto it = mergedEpisodes.cbegin(); it != mergedEpisodes.cend(); ++it) relocated.insert(it.key(), it.value());
    if (!relocateStoryImpacts(m_database, draft, relocated, errorMessage)) {
        rollback();
        return false;
    }

    if (!saveVoiceProfiles(m_database, draft.voiceProfiles, errorMessage)) {
        rollback();
        return false;
    }
    if (!saveDialogueLines(m_database, draft.dialogueLines, errorMessage)
        || !saveSoundCues(m_database, draft.soundCues, errorMessage)
        || !saveSubtitleTracks(m_database, draft.subtitleTracks, errorMessage)
        || !saveSequenceHistories(m_database, previousDraft.editSequences, draft.editSequences, historyMove, errorMessage)
        || !saveEditSequences(m_database, draft.editSequences, errorMessage)
        || !saveVoiceAuthorizations(m_database, draft.voiceAuthorizations, errorMessage)) {
        rollback();
        return false;
    }
    const QDateTime savedAt = QDateTime::currentDateTimeUtc();
    {
        QSqlQuery timestampQuery(m_database);
        timestampQuery.prepare(QStringLiteral(
            "UPDATE project_info SET updated_at=? WHERE singleton=1"));
        timestampQuery.addBindValue(savedAt.toString(Qt::ISODateWithMs));
        if (!timestampQuery.exec() || timestampQuery.numRowsAffected() != 1) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法更新最近保存时间"),
                                        timestampQuery.lastError()));
            rollback();
            return false;
        }
    }
    if (!m_database.commit()) {
        assignError(errorMessage,
                    databaseFailure(QStringLiteral("无法提交作品修改"), m_database.lastError()));
        rollback();
        return false;
    }

    m_currentProject.lastSavedAt = savedAt;
    m_currentProject.contentStatus = draft.contentStatus;
    if (errorMessage != nullptr) {
        errorMessage->clear();
    }
    return true;
}

QVariantList ProjectRepository::loadHistory(const QString& scopeType,
                                            const QString& scopeId,
                                            QString* errorMessage) const
{
    QVariantList entries;
    if (!hasOpenProject()) {
        assignError(errorMessage, QStringLiteral("没有已打开的作品。"));
        return entries;
    }
    if (scopeType != QStringLiteral("project") && scopeType != QStringLiteral("episode")
        && scopeType != QStringLiteral("bible_item") && scopeType != QStringLiteral("scene")
        && scopeType != QStringLiteral("script_block")
        && scopeType != QStringLiteral("script_version")
        && scopeType != QStringLiteral("storyboard_version")) {
        assignError(errorMessage, QStringLiteral("历史记录范围无效。"));
        return entries;
    }
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "SELECT revision_id, created_at, summary, snapshot_json FROM content_history "
        "WHERE scope_type=? AND scope_id=? ORDER BY created_at DESC, rowid DESC LIMIT 100"));
    query.addBindValue(scopeType);
    query.addBindValue(scopeId);
    if (!query.exec()) {
        assignError(errorMessage,
                    databaseFailure(QStringLiteral("无法读取修改历史"), query.lastError()));
        return entries;
    }
    while (query.next()) {
        QVariantMap entry;
        entry.insert(QStringLiteral("id"), query.value(0).toString());
        entry.insert(QStringLiteral("createdAt"), query.value(1).toString());
        entry.insert(QStringLiteral("summary"), query.value(2).toString());
        const QJsonDocument snapshot = QJsonDocument::fromJson(
            query.value(3).toString().toUtf8());
        entry.insert(QStringLiteral("snapshot"),
                     QString::fromUtf8(snapshot.toJson(QJsonDocument::Indented)));
        entries.append(entry);
    }
    if (errorMessage != nullptr) {
        errorMessage->clear();
    }
    return entries;
}

bool ProjectRepository::createStoryboardVersion(const QString& episodeId,
                                                const QString& title,
                                                const QJsonObject& snapshot,
                                                QString* errorMessage)
{
    if (!hasOpenProject()) {
        assignError(errorMessage, QStringLiteral("没有已打开的作品。"));
        return false;
    }
    if (QUuid::fromString(episodeId).isNull() || title.trimmed().isEmpty()
        || title.trimmed().size() > 120
        || snapshot.value(QStringLiteral("format")).toString()
               != QStringLiteral("sceneforge.storyboard-version.v1")
        || snapshot.value(QStringLiteral("episodeId")).toString() != episodeId
        || !snapshot.value(QStringLiteral("shots")).isArray()
        || !snapshot.value(QStringLiteral("visualReferenceLinks")).isArray()) {
        assignError(errorMessage, QStringLiteral("分镜路线版本的标题或快照无效。"));
        return false;
    }
    QSqlQuery episodeQuery(m_database);
    episodeQuery.prepare(QStringLiteral("SELECT 1 FROM episodes WHERE episode_id=?"));
    episodeQuery.addBindValue(episodeId);
    if (!episodeQuery.exec() || !episodeQuery.next()) {
        assignError(errorMessage, QStringLiteral("分镜路线所属剧集不存在。"));
        return false;
    }
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "INSERT INTO content_history(revision_id, scope_type, scope_id, created_at, summary, snapshot_json) "
        "VALUES(?, 'storyboard_version', ?, ?, ?, ?)"));
    query.addBindValue(QUuid::createUuid().toString(QUuid::WithoutBraces));
    query.addBindValue(episodeId);
    query.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
    query.addBindValue(title.trimmed());
    query.addBindValue(jsonText(snapshot));
    if (!query.exec()) {
        assignError(errorMessage,
                    databaseFailure(QStringLiteral("无法保存分镜路线版本"), query.lastError()));
        return false;
    }
    if (errorMessage) errorMessage->clear();
    return true;
}

QVariantMap ProjectRepository::loadQualityFindingReviews(QString* errorMessage) const
{
    if (!hasOpenProject()) {
        assignError(errorMessage, QStringLiteral("没有已打开的作品。"));
        return {};
    }
    return loadQualityReviews(m_database, errorMessage);
}

bool ProjectRepository::appendDeliveryReview(const QVariantMap& report, QString* errorMessage)
{
    const auto json = QJsonDocument::fromVariant(report).toJson(QJsonDocument::Compact);
    if (!hasOpenProject() || report.value("basisDigest").toString().size() != 64
        || QUuid::fromString(report.value("versionId").toString()).isNull() || json.size() > 4 * 1024 * 1024) {
        assignError(errorMessage, QStringLiteral("交付复核身份或大小无效。")); return false;
    }
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("INSERT INTO content_history(revision_id,scope_type,scope_id,created_at,summary,snapshot_json) "
        "VALUES(?,'delivery_review',?,?,?,?)"));
    query.addBindValue(QUuid::createUuid().toString(QUuid::WithoutBraces));
    query.addBindValue(m_currentProject.id);
    query.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
    query.addBindValue(QStringLiteral("交付检查与处理记录"));
    query.addBindValue(QString::fromUtf8(json));
    if (!query.exec()) { assignError(errorMessage, databaseFailure(QStringLiteral("无法保存交付复核"), query.lastError())); return false; }
    if (errorMessage) errorMessage->clear();
    return true;
}

QVariantMap ProjectRepository::deliveryPreferences(QString* errorMessage) const
{
    if (errorMessage) errorMessage->clear();
    if (!hasOpenProject()) return {};
    QSqlQuery query(m_database);
    if (!query.exec(QStringLiteral("SELECT snapshot_json FROM content_history WHERE scope_type='delivery_preferences' ORDER BY rowid DESC LIMIT 1"))) {
        assignError(errorMessage, query.lastError().text()); return {};
    }
    if (!query.next()) return {};
    const auto json = QJsonDocument::fromJson(query.value(0).toByteArray());
    if (!json.isObject()) { assignError(errorMessage, QStringLiteral("交付预设记录损坏。")); return {}; }
    return json.object().toVariantMap();
}

bool ProjectRepository::saveDeliveryPreferences(const QVariantMap& preferences, QString* errorMessage)
{
    const auto json = QJsonDocument::fromVariant(preferences).toJson(QJsonDocument::Compact);
    if (!hasOpenProject() || json.size() > 1024 * 1024 || preferences.size() > 2
        || std::any_of(preferences.keyBegin(), preferences.keyEnd(), [](const auto& key) { return key != "customPresets" && key != "disabledPresets"; })
        || (preferences.contains("customPresets") && preferences.value("customPresets").metaType().id() != QMetaType::QVariantList)
        || (preferences.contains("disabledPresets") && preferences.value("disabledPresets").metaType().id() != QMetaType::QStringList)) {
        assignError(errorMessage, QStringLiteral("交付预设记录格式或大小无效。")); return false;
    }
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("INSERT INTO content_history(revision_id,scope_type,scope_id,created_at,summary,snapshot_json) "
        "VALUES(?,'delivery_preferences',?,?,?,?)"));
    query.addBindValue(QUuid::createUuid().toString(QUuid::WithoutBraces)); query.addBindValue(m_currentProject.id);
    query.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
    query.addBindValue(QStringLiteral("交付预设设置")); query.addBindValue(QString::fromUtf8(json));
    if (!query.exec()) { assignError(errorMessage, query.lastError().text()); return false; }
    if (errorMessage) errorMessage->clear(); return true;
}

QVariantList ProjectRepository::deliveryReviewHistory(QString* errorMessage) const
{
    if (!hasOpenProject()) { assignError(errorMessage, QStringLiteral("没有已打开的作品。")); return {}; }
    QSqlQuery query(m_database);
    // 不依赖旧作品身份，恢复为独立作品后仍可查看原检查依据。
    if (!query.exec(QStringLiteral("SELECT revision_id,created_at,snapshot_json FROM content_history "
                                  "WHERE scope_type='delivery_review' ORDER BY rowid DESC LIMIT 100"))) {
        assignError(errorMessage, databaseFailure(QStringLiteral("无法读取交付复核历史"), query.lastError())); return {};
    }
    QVariantList result;
    while (query.next()) {
        const auto json = QJsonDocument::fromJson(query.value(2).toByteArray());
        if (!json.isObject()) { assignError(errorMessage, QStringLiteral("交付检查历史损坏，不能视为通过。")); return {}; }
        auto row = json.object().toVariantMap();
        row.insert("recordId", query.value(0)); row.insert("recordedAt", query.value(1)); result.append(row);
    }
    if (query.lastError().isValid()) { assignError(errorMessage, query.lastError().text()); return {}; }
    if (errorMessage) errorMessage->clear();
    return result;
}

bool ProjectRepository::replaceSequenceReviewRun(const QString& versionId, const QString& revisionId, qint64 firstFrame, qint64 endFrame,
    const QVariantList& findings, const QVariantMap& analysis, QString* errorMessage)
{
    if (!hasOpenProject()) { assignError(errorMessage, QStringLiteral("没有已打开的作品。")); return false; }
    return writeSequenceReviewRun(m_database, versionId, revisionId, firstFrame, endFrame, findings, analysis, errorMessage);
}

QVariantMap ProjectRepository::loadSequenceReviewWorkspace(const QString& versionId, const QString& revisionId, QString* errorMessage) const
{
    if (!hasOpenProject()) { assignError(errorMessage, QStringLiteral("没有已打开的作品。")); return {}; }
    return sceneforge::project::loadSequenceReviewWorkspace(m_database, versionId, revisionId, errorMessage);
}

QVariantList ProjectRepository::loadStoryImpacts(QString* errorMessage) const
{
    QVariantList impacts;
    if (!hasOpenProject()) {
        assignError(errorMessage, QStringLiteral("没有已打开的作品。"));
        return impacts;
    }
    QSqlQuery query(m_database);
    if (!query.exec(QStringLiteral(
            "SELECT impact_id, source_item_id, source_item_name, change_summary, target_type, "
            "episode_id, episode_title, scene_id, scene_title, script_block_id, block_type, "
        "shot_id, shot_title, visual_reference_id, visual_reference_title, evidence, "
        "assessment_status, review_status, reason, created_at "
            "FROM story_impact_findings ORDER BY created_at DESC, rowid DESC"))) {
        assignError(errorMessage,
                    databaseFailure(QStringLiteral("无法读取设定变化影响记录"),
                                    query.lastError()));
        return impacts;
    }
    while (query.next()) {
        impacts.append(QVariantMap{
            {QStringLiteral("id"), query.value(0).toString()},
            {QStringLiteral("sourceItemId"), query.value(1).toString()},
            {QStringLiteral("sourceItemName"), query.value(2).toString()},
            {QStringLiteral("changeSummary"), query.value(3).toString()},
            {QStringLiteral("targetType"), query.value(4).toString()},
            {QStringLiteral("episodeId"), query.value(5).toString()},
            {QStringLiteral("episodeTitle"), query.value(6).toString()},
            {QStringLiteral("sceneId"), query.value(7).toString()},
            {QStringLiteral("sceneTitle"), query.value(8).toString()},
            {QStringLiteral("scriptBlockId"), query.value(9).toString()},
            {QStringLiteral("blockType"), query.value(10).toString()},
            {QStringLiteral("shotId"), query.value(11).toString()},
            {QStringLiteral("shotTitle"), query.value(12).toString()},
            {QStringLiteral("visualReferenceId"), query.value(13).toString()},
            {QStringLiteral("visualReferenceTitle"), query.value(14).toString()},
            {QStringLiteral("evidence"), query.value(15).toString()},
            {QStringLiteral("assessmentStatus"), query.value(16).toString()},
            {QStringLiteral("reviewStatus"), query.value(17).toString()},
            {QStringLiteral("reason"), query.value(18).toString()},
            {QStringLiteral("createdAt"), query.value(19).toString()}
        });
    }
    if (errorMessage != nullptr) {
        errorMessage->clear();
    }
    return impacts;
}

bool ProjectRepository::setStoryImpactReview(const QString& impactId,
                                             const QString& status,
                                             const QString& reason,
                                             QString* errorMessage)
{
    if (!hasOpenProject()) {
        assignError(errorMessage, QStringLiteral("没有已打开的作品。"));
        return false;
    }
    if (QUuid::fromString(impactId).isNull()
        || (status != QStringLiteral("open")
            && status != QStringLiteral("reviewed")
            && status != QStringLiteral("intentional"))
        || (status == QStringLiteral("intentional") && reason.trimmed().isEmpty())) {
        assignError(errorMessage,
                    QStringLiteral("影响复核状态无效；确认有意例外时必须填写理由。"));
        return false;
    }
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "UPDATE story_impact_findings SET review_status=?, reason=?, updated_at=? "
        "WHERE impact_id=? AND (?='open' OR assessment_status='located')"));
    query.addBindValue(status);
    query.addBindValue(status == QStringLiteral("intentional")
                           ? reason.trimmed() : QStringLiteral(""));
    query.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
    query.addBindValue(impactId);
    query.addBindValue(status);
    if (!query.exec() || query.numRowsAffected() != 1) {
        assignError(errorMessage,
                    databaseFailure(QStringLiteral(
                                        "无法保存影响复核状态；未定位的影响不能标记为已复核或有意例外"),
                                    query.lastError()));
        return false;
    }
    if (errorMessage != nullptr) {
        errorMessage->clear();
    }
    return true;
}

bool ProjectRepository::setQualityFindingStatus(const QString& findingId, const QString& status,
                                                QString* errorMessage, const QString& reason)
{
    if (!hasOpenProject()) {
        assignError(errorMessage, QStringLiteral("没有已打开的作品。"));
        return false;
    }
    return writeQualityReview(m_database, findingId, status, reason, errorMessage);
}

bool ProjectRepository::setArchived(bool archived, QString* errorMessage)
{
    if (!hasOpenProject()) {
        assignError(errorMessage, QStringLiteral("没有已打开的作品。"));
        return false;
    }
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("UPDATE project_info SET archived=? WHERE singleton=1"));
    query.addBindValue(archived ? 1 : 0);
    if (!query.exec() || query.numRowsAffected() != 1) {
        assignError(errorMessage, databaseFailure(QStringLiteral("无法修改作品归档状态"),
                                                  query.lastError()));
        return false;
    }
    m_currentProject.archived = archived;
    if (errorMessage != nullptr) {
        errorMessage->clear();
    }
    return true;
}

bool ProjectRepository::moveToTrash(QString* errorMessage, const platform::TrashOperation& operation)
{
    if (!hasOpenProject() || !isDirectChildOfLibrary(m_currentProject.path)) {
        assignError(errorMessage, QStringLiteral("仅允许移除当前资料库中的作品目录。"));
        return false;
    }
    const QString path = m_currentProject.path;
    const auto accessGuard = lockProjectAccess(path, errorMessage);
    if (!accessGuard) return false;
    // 回收站移动需要释放目录内句柄；目录外访问锁覆盖释放到系统操作返回的间隙。
    releaseDatabase();
    if (m_projectLock != nullptr) {
        m_projectLock->unlock();
        m_projectLock.reset();
    }
    QString failure;
    const bool moved = operation ? operation(path, &failure) : platform::moveToTrash(path, &failure);
    closeProject();
    if (!moved || QFileInfo::exists(path)) {
        // 系统失败可能产生部分结果，不能仅凭目录存在就宣称其中全部文件保持不变。
        assignError(errorMessage, QStringLiteral("系统未确认作品已完整移到回收站。请核对原位置与回收站，再重新检查范围。原位置：%1。%2")
            .arg(path, failure));
        return false;
    }
    if (errorMessage != nullptr) {
        errorMessage->clear();
    }
    return true;
}

void ProjectRepository::closeProject()
{
    releaseDatabase();
    if (m_projectLock != nullptr) {
        m_projectLock->unlock();
        m_projectLock.reset();
    }
    m_currentProject = {};
}

bool ProjectRepository::hasOpenProject() const
{
    return !m_currentProject.id.isEmpty() && m_database.isOpen();
}

ProjectInfo ProjectRepository::currentProject() const
{
    return m_currentProject;
}

bool ProjectRepository::openConnection(const QString& databasePath,
                                       const QString& connectionName,
                                       QSqlDatabase* database,
                                       QString* errorMessage) const
{
    QSqlDatabase connection = QSqlDatabase::addDatabase("QSQLITE", connectionName);
    connection.setDatabaseName(databasePath);
    connection.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=1500"));
    if (!connection.open()) {
        assignError(errorMessage,
                    databaseFailure(QStringLiteral("无法打开作品数据库"), connection.lastError()));
        connection = QSqlDatabase();
        QSqlDatabase::removeDatabase(connectionName);
        return false;
    }

    bool walEnabled = false;
    {
        QSqlQuery pragmas(connection);
        walEnabled = pragmas.exec(QStringLiteral("PRAGMA journal_mode=WAL"))
                     && pragmas.next()
                     && pragmas.value(0).toString().compare(QStringLiteral("wal"),
                                                            Qt::CaseInsensitive) == 0;
        if (!walEnabled) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法启用作品数据库写入模式"),
                                        pragmas.lastError()));
        }
    }
    if (!walEnabled) {
        closeConnection(&connection, connectionName);
        return false;
    }
    bool foreignKeysEnabled = false;
    {
        QSqlQuery pragmas(connection);
        foreignKeysEnabled = pragmas.exec(QStringLiteral("PRAGMA foreign_keys=ON"));
        if (!foreignKeysEnabled) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法启用数据关联约束"),
                                        pragmas.lastError()));
        }
    }
    if (!foreignKeysEnabled) {
        closeConnection(&connection, connectionName);
        return false;
    }

    *database = connection;
    return true;
}

bool ProjectRepository::migrateProjectDatabase(QSqlDatabase& database,
                                               const QString& projectPath,
                                               QString* errorMessage) const
{
    QVariant schemaVersion;
    if (!readScalar(database, QStringLiteral("PRAGMA user_version"),
                    &schemaVersion, errorMessage)) {
        return false;
    }
    if (schemaVersion.toInt() == 67) {
        return true;
    }
    if (schemaVersion.toInt() < 1 || schemaVersion.toInt() > 67) {
        assignError(errorMessage, QStringLiteral("作品数据库版本不受当前应用支持。"));
        return false;
    }

    if (schemaVersion.toInt() < 38 && database.tables().contains(QStringLiteral("edit_sequence_history"))) {
        assignError(errorMessage, QStringLiteral("旧版数据库包含未来剪辑历史表，未执行迁移，请保留原件供检查。")); return false;
    }
    if (schemaVersion.toInt() < 36 && database.tables().contains(QStringLiteral("edit_sequence_versions"))) {
        assignError(errorMessage, QStringLiteral("旧版数据库包含未来剪辑表，未执行迁移，请保留原件供检查。")); return false;
    }
    if (schemaVersion.toInt() < 35 && database.tables().contains(QStringLiteral("subtitle_tracks"))) {
        assignError(errorMessage, QStringLiteral("旧版数据库包含未来字幕表，未执行迁移，请保留原件供检查。")); return false;
    }
    if (schemaVersion.toInt() < 64 && database.tables().contains(QStringLiteral("sequence_review_runs"))) {
        assignError(errorMessage, QStringLiteral("旧版数据库包含未来成片问题工作台，未执行迁移，请保留原件供检查。")); return false;
    }

    // 在任何逐版本写入之前拒绝未来字段，避免先升级到 v33 才发现来源版本不合法。
    if (schemaVersion.toInt() >= 25 && schemaVersion.toInt() < 34 && !validateNoPrematureDialogueMix(database, errorMessage)) return false;
    if (schemaVersion.toInt() >= 36 && schemaVersion.toInt() < 39 && !validatePreSequenceFormat(database, errorMessage)) return false;
    if (schemaVersion.toInt() == 39 && !validatePreSequenceTiming(database, errorMessage)) return false;
    if (schemaVersion.toInt() == 40 && !validatePreSequenceAnnotations(database, errorMessage)) return false;
    if (schemaVersion.toInt() == 41 && !validatePreSequenceGroups(database, errorMessage)) return false;
    if (schemaVersion.toInt() == 42 && !validatePreSubtitlePresentation(database, errorMessage)) return false;
    if (schemaVersion.toInt() == 45 && !validatePreSequenceImages(database, errorMessage)) return false;
    if (schemaVersion.toInt() == 46 && !validatePreSequenceLocks(database, errorMessage)) return false;
    if (schemaVersion.toInt() == 47 && !validatePreSequenceWindows(database, errorMessage)) return false;
    if (schemaVersion.toInt() == 48 && !validatePreSequenceHandles(database, errorMessage)) return false;
    if (schemaVersion.toInt() == 49 && !validatePreSequenceSynchronization(database, errorMessage)) return false;
    if (schemaVersion.toInt() == 50 && !validatePreSequenceProduction(database, errorMessage)) return false;
    if (schemaVersion.toInt() == 51 && !validatePreSequenceMulticam(database, errorMessage)) return false;
    if (schemaVersion.toInt() == 52 && !validatePreSequenceVideoEffects(database, errorMessage)) return false;
    if (schemaVersion.toInt() == 53 && !validatePreSequenceVideoRetime(database, errorMessage)) return false;
    if (schemaVersion.toInt() == 54 && !validatePreSequenceVideoTransitions(database, errorMessage)) return false;
    if (schemaVersion.toInt() == 55 && !validatePreSequenceColorGrade(database, errorMessage)) return false;
    if (schemaVersion.toInt() == 56 && !validatePreSequenceVideoMask(database, errorMessage)) return false;
    if (schemaVersion.toInt() == 57 && !validatePreSequenceChromaKey(database, errorMessage)) return false;
    if (schemaVersion.toInt() == 58 && !validatePreSequenceImageFilters(database, errorMessage)) return false;
    if (schemaVersion.toInt() == 59 && !validatePreSequenceMotion(database, errorMessage)) return false;
    if (schemaVersion.toInt() == 60 && !validatePreGraphicAnimation(database, errorMessage)) return false;
    if (schemaVersion.toInt() == 61 && !validatePreSequenceSubtitleStyle(database, errorMessage)) return false;
    if (schemaVersion.toInt() == 62 && !validatePreSequenceAudioAutomation(database, errorMessage)) return false;
    if (schemaVersion.toInt() == 44 && !validatePreSequenceGraphics(database, errorMessage)) return false;
    if (schemaVersion.toInt() == 43 && !validatePreSubtitleOrigin(database, errorMessage)) return false;

    const QString migrationBackupDirectory = QDir(projectPath).filePath(
        QStringLiteral("backups/migrations"));
    if (!QDir().mkpath(migrationBackupDirectory)) {
        assignError(errorMessage,
                    QStringLiteral("迁移前无法创建备份目录，原作品保持不变。"));
        return false;
    }
    const QString backupPath = QDir(migrationBackupDirectory).filePath(
        QStringLiteral("before-schema-") + QString::number(schemaVersion.toInt() + 1)
        + QLatin1Char('-')
        + QUuid::createUuid().toString(QUuid::WithoutBraces)
        + QStringLiteral(".sqlite"));
    {
        QSqlQuery backup(database);
        if (!backup.exec(QStringLiteral("VACUUM INTO ") + sqlString(backupPath))) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法创建迁移前备份，作品未迁移"),
                                        backup.lastError()));
            return false;
        }
    }

    bool backupIsValid = false;
    const QString backupConnectionName = QStringLiteral("migration-backup-")
                                         + QUuid::createUuid().toString(QUuid::WithoutBraces);
    {
        QSqlDatabase backup = QSqlDatabase::addDatabase("QSQLITE", backupConnectionName);
        backup.setDatabaseName(backupPath);
        backup.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
        if (backup.open()) {
            QSqlQuery integrity(backup);
            backupIsValid = integrity.exec(QStringLiteral("PRAGMA integrity_check"))
                            && integrity.next()
                            && integrity.value(0).toString() == QStringLiteral("ok");
            backup.close();
        }
    }
    QSqlDatabase::removeDatabase(backupConnectionName);
    if (!backupIsValid) {
        assignError(errorMessage,
                    QStringLiteral("迁移前备份校验失败；原作品保持不变，备份文件已保留。"));
        return false;
    }

    if (schemaVersion.toInt() == 65) {
        QSqlQuery foreignKeys(database);
        if (!foreignKeys.exec(QStringLiteral("PRAGMA foreign_keys=OFF")) || !database.transaction()) {
            assignError(errorMessage, QStringLiteral("无法开始本地化词条数据库迁移；原作品保持不变。"));
            foreignKeys.exec(QStringLiteral("PRAGMA foreign_keys=ON"));
            return false;
        }
        const auto migrate = [&](const QString& statement) {
            QSqlQuery query(database);
            if (query.exec(statement)) return true;
            assignError(errorMessage, databaseFailure(QStringLiteral("本地化词条数据库迁移失败"), query.lastError()));
            return false;
        };
        bool ok = migrate(QStringLiteral("CREATE TABLE bible_items_v66 ("
            "item_id TEXT PRIMARY KEY, item_type TEXT NOT NULL CHECK(item_type IN "
            "('project_position','story_rule','era','character','location','relationship','prop','visual_tone','continuity_fact','localization_term')), "
            "name TEXT NOT NULL, description TEXT NOT NULL DEFAULT '', "
            "content_status TEXT NOT NULL DEFAULT 'draft' CHECK(content_status IN ('draft','confirmed')), "
            "certainty_status TEXT NOT NULL DEFAULT 'provisional' CHECK(certainty_status IN ('confirmed','provisional','undecided','immutable')), "
            "details_json TEXT NOT NULL DEFAULT '{}', references_json TEXT NOT NULL DEFAULT '[]', "
            "created_at TEXT NOT NULL, updated_at TEXT NOT NULL)"))
            && migrate(QStringLiteral("INSERT INTO bible_items_v66(item_id,item_type,name,description,content_status,certainty_status,details_json,references_json,created_at,updated_at) "
                "SELECT item_id,item_type,name,description,content_status,certainty_status,details_json,references_json,created_at,updated_at FROM bible_items"))
            && migrate(QStringLiteral("DROP TABLE bible_items"))
            && migrate(QStringLiteral("ALTER TABLE bible_items_v66 RENAME TO bible_items"))
            && migrate(QStringLiteral("CREATE UNIQUE INDEX bible_items_type_name ON bible_items(item_type,name COLLATE NOCASE)"));
        if (ok) {
            QSqlQuery check(database);
            if (!check.exec(QStringLiteral("PRAGMA foreign_key_check")) || check.next()) {
                assignError(errorMessage, QStringLiteral("本地化词条迁移后的作品关联校验失败；原作品已回滚。"));
                ok = false;
            }
        }
        if (ok) ok = migrate(QStringLiteral("PRAGMA user_version=66"));
        if (!ok || !database.commit()) {
            if (ok) assignError(errorMessage, QStringLiteral("本地化词条数据库迁移提交失败。"));
            database.rollback();
            foreignKeys.exec(QStringLiteral("PRAGMA foreign_keys=ON"));
            return false;
        }
        if (!foreignKeys.exec(QStringLiteral("PRAGMA foreign_keys=ON"))) {
            assignError(errorMessage, QStringLiteral("迁移完成但无法重新启用作品关联约束。"));
            return false;
        }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }

    if (schemaVersion.toInt() == 66) {
        if (!database.transaction()) {
            assignError(errorMessage, databaseFailure(QStringLiteral("无法开始本地化词条身份迁移"), database.lastError()));
            return false;
        }
        const auto migrate = [&](const QString& statement) {
            QSqlQuery query(database);
            if (query.exec(statement)) return true;
            assignError(errorMessage, databaseFailure(QStringLiteral("本地化词条身份迁移失败"), query.lastError()));
            return false;
        };
        bool ok = migrate(QStringLiteral("DROP INDEX bible_items_type_name"))
            && migrate(QStringLiteral("CREATE UNIQUE INDEX bible_items_type_name ON bible_items("
                "item_type, name COLLATE NOCASE, "
                "CASE WHEN item_type='localization_term' THEN lower(trim(CAST(COALESCE(json_extract(details_json,'$.sourceLanguage'),'') AS TEXT))) ELSE '' END, "
                "CASE WHEN item_type='localization_term' THEN lower(trim(CAST(COALESCE(json_extract(details_json,'$.targetLanguage'),'') AS TEXT))) ELSE '' END)"));
        if (ok) {
            QSqlQuery check(database);
            if (!check.exec(QStringLiteral("PRAGMA foreign_key_check")) || check.next()) {
                assignError(errorMessage, QStringLiteral("本地化词条身份迁移后的作品关联校验失败；原作品已回滚。"));
                ok = false;
            }
        }
        if (ok) ok = migrate(QStringLiteral("PRAGMA user_version=67"));
        if (!ok || !database.commit()) {
            if (ok) assignError(errorMessage, QStringLiteral("本地化词条身份迁移提交失败。"));
            database.rollback();
            return false;
        }
        return true;
    }

    if (!database.transaction()) {
        assignError(errorMessage,
                    databaseFailure(QStringLiteral("无法开始作品数据库迁移"),
                                    database.lastError()));
        return false;
    }
    const auto execute = [&](const QString& statement) {
        QSqlQuery query(database);
        if (query.exec(statement)) {
            return true;
        }
        assignError(errorMessage,
                    databaseFailure(QStringLiteral("作品数据库迁移失败"), query.lastError()));
        return false;
    };
    const auto rollback = [&]() {
        if (!database.rollback() && errorMessage != nullptr) {
            *errorMessage += QStringLiteral("；同时回滚失败：")
                             + database.lastError().text();
        }
    };

    if (schemaVersion.toInt() == 64) {
        QList<SubtitleTrackDraft> subtitles;
        if (!loadSubtitleTracks(database, &subtitles, errorMessage) || !execute(QStringLiteral("PRAGMA user_version=65"))) {
            rollback(); return false;
        }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("正式字幕轨升级提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }
    if (schemaVersion.toInt() == 63) {
        if (!createSequenceReviewRunTable(database, errorMessage) || !execute(QStringLiteral("PRAGMA user_version=64"))) {
            rollback(); return false;
        }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("成片问题工作台升级提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }
    if (schemaVersion.toInt() == 62) {
        if (!validatePreSequenceAudioAutomation(database, errorMessage) || !execute(QStringLiteral("PRAGMA user_version=63"))) {
            rollback(); return false;
        }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("声音自动化升级提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }
    if (schemaVersion.toInt() == 61) {
        if (!validatePreSequenceSubtitleStyle(database, errorMessage) || !execute(QStringLiteral("PRAGMA user_version=62"))) {
            rollback(); return false;
        }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("字幕样式升级提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }
    if (schemaVersion.toInt() == 60) {
        if (!validatePreGraphicAnimation(database, errorMessage) || !execute(QStringLiteral("PRAGMA user_version=61"))) {
            rollback(); return false;
        }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("图形动画升级提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }
    if (schemaVersion.toInt() == 59) {
        if (!validatePreSequenceMotion(database, errorMessage) || !execute(QStringLiteral("PRAGMA user_version=60"))) {
            rollback(); return false;
        }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("剪辑运动轨迹升级提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }
    if (schemaVersion.toInt() == 58) {
        if (!validatePreSequenceImageFilters(database, errorMessage) || !execute(QStringLiteral("PRAGMA user_version=59"))) {
            rollback(); return false;
        }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("剪辑画面滤镜升级提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }
    if (schemaVersion.toInt() == 57) {
        if (!validatePreSequenceChromaKey(database, errorMessage) || !execute(QStringLiteral("PRAGMA user_version=58"))) {
            rollback(); return false;
        }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("剪辑色键升级提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }
    if (schemaVersion.toInt() == 56) {
        if (!validatePreSequenceVideoMask(database, errorMessage) || !execute(QStringLiteral("PRAGMA user_version=57"))) {
            rollback(); return false;
        }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("剪辑遮罩升级提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }
    if (schemaVersion.toInt() == 55) {
        if (!validatePreSequenceColorGrade(database, errorMessage) || !execute(QStringLiteral("PRAGMA user_version=56"))) {
            rollback(); return false;
        }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("剪辑调色升级提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }
    if (schemaVersion.toInt() == 54) {
        if (!validatePreSequenceVideoTransitions(database, errorMessage) || !execute(QStringLiteral("PRAGMA user_version=55"))) {
            rollback(); return false;
        }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("剪辑画面转场升级提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }
    if (schemaVersion.toInt() == 53) {
        if (!validatePreSequenceVideoRetime(database, errorMessage) || !execute(QStringLiteral("PRAGMA user_version=54"))) {
            rollback(); return false;
        }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("剪辑时间重映射升级提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }
    if (schemaVersion.toInt() == 52) {
        if (!validatePreSequenceVideoEffects(database, errorMessage) || !execute(QStringLiteral("PRAGMA user_version=53"))) {
            rollback(); return false;
        }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("剪辑画面效果升级提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }
    if (schemaVersion.toInt() == 51) {
        if (!validatePreSequenceMulticam(database, errorMessage) || !execute(QStringLiteral("PRAGMA user_version=52"))) {
            rollback(); return false;
        }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("剪辑多机位升级提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }
    if (schemaVersion.toInt() == 50) {
        if (!validatePreSequenceProduction(database, errorMessage) || !execute(QStringLiteral("PRAGMA user_version=51"))) {
            rollback(); return false;
        }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("剪辑制作状态升级提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }
    if (schemaVersion.toInt() == 49) {
        if (!validatePreSequenceSynchronization(database, errorMessage) || !execute(QStringLiteral("PRAGMA user_version=50"))) {
            rollback(); return false;
        }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("剪辑同步关系升级提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }
    if (schemaVersion.toInt() == 48) {
        if (!validatePreSequenceHandles(database, errorMessage) || !execute(QStringLiteral("PRAGMA user_version=49"))) {
            rollback(); return false;
        }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("剪辑素材余量升级提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }
    if (schemaVersion.toInt() == 47) {
        if (!validatePreSequenceWindows(database, errorMessage) || !execute(QStringLiteral("PRAGMA user_version=48"))) {
            rollback(); return false;
        }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("剪辑播放选区升级提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }
    if (schemaVersion.toInt() == 46) {
        if (!validatePreSequenceLocks(database, errorMessage) || !execute(QStringLiteral("PRAGMA user_version=47"))) {
            rollback(); return false;
        }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("剪辑锁定保护升级提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }
    if (schemaVersion.toInt() == 45) {
        if (!validatePreSequenceImages(database, errorMessage) || !execute(QStringLiteral("PRAGMA user_version=46"))) {
            rollback(); return false;
        }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("静态图片剪辑升级提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }
    if (schemaVersion.toInt() == 44) {
        if (!validatePreSequenceGraphics(database, errorMessage) || !execute(QStringLiteral("PRAGMA user_version=45"))) {
            rollback(); return false;
        }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("图形轨升级提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }
    if (schemaVersion.toInt() == 43) {
        if (!validatePreSubtitleOrigin(database, errorMessage) || !execute(QStringLiteral("PRAGMA user_version=44"))) {
            rollback(); return false;
        }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("跨分集字幕来源升级提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }
    if (schemaVersion.toInt() == 42) {
        if (!validatePreSubtitlePresentation(database, errorMessage) || !execute(QStringLiteral("PRAGMA user_version=43"))) {
            rollback(); return false;
        }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("字幕显示状态升级提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }
    if (schemaVersion.toInt() == 41) {
        if (!validatePreSequenceGroups(database, errorMessage) || !execute(QStringLiteral("PRAGMA user_version=42"))) {
            rollback(); return false;
        }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("剪辑分组升级提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }
    if (schemaVersion.toInt() == 40) {
        if (!validatePreSequenceAnnotations(database, errorMessage) || !execute(QStringLiteral("PRAGMA user_version=41"))) {
            rollback(); return false;
        }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("剪辑标记升级提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }
    if (schemaVersion.toInt() == 39) {
        if (!validatePreSequenceTiming(database, errorMessage) || !execute(QStringLiteral("PRAGMA user_version=40"))) {
            rollback(); return false;
        }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("剪辑精确边界升级提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }
    if (schemaVersion.toInt() == 38) {
        if (!validatePreSequenceFormat(database, errorMessage) || !execute(QStringLiteral("PRAGMA user_version=39"))) {
            rollback(); return false;
        }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("剪辑规格升级提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }
    if (schemaVersion.toInt() == 37) {
        if (!migrateSequenceHistories(database, errorMessage) || !execute(QStringLiteral("PRAGMA user_version=38"))) {
            rollback(); return false;
        }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("剪辑历史迁移提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }
    if (schemaVersion.toInt() == 36) {
        if (!migrateSequenceSubtitleBindings(database, errorMessage) || !execute(QStringLiteral("PRAGMA user_version=37"))) {
            rollback(); return false;
        }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("剪辑字幕关联迁移提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }
    if (schemaVersion.toInt() == 35) {
        QList<SubtitleTrackDraft> subtitles;
        if (!validateStoredDialogueAudio(database, errorMessage) || !loadSubtitleTracks(database, &subtitles, errorMessage)
            || !createEditSequenceTable(database, errorMessage) || !execute(QStringLiteral("PRAGMA user_version=36"))) {
            rollback(); return false;
        }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("剪辑版本迁移提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }
    if (schemaVersion.toInt() == 34) {
        if (!validateStoredDialogueAudio(database, errorMessage) || !createSubtitleTrackTable(database, errorMessage)
            || !execute(QStringLiteral("PRAGMA user_version=35"))) {
            rollback(); return false;
        }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("字幕轨迁移提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }
    if (schemaVersion.toInt() == 33) {
        if (!validatePreDialogueMix(database, errorMessage) || !execute(QStringLiteral("PRAGMA user_version=34"))) {
            rollback(); return false;
        }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("对白混音设置迁移提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }
    if (schemaVersion.toInt() == 32) {
        if (!validatePreSpeechPlan(database, errorMessage) || !execute(QStringLiteral("PRAGMA user_version=33"))) {
            rollback(); return false;
        }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("朗读控制迁移提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }
    if (schemaVersion.toInt() == 31) {
        if (!validatePreVoiceSelection(database, errorMessage) || !execute(QStringLiteral("PRAGMA user_version=32"))) {
            rollback(); return false;
        }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("角色声音选择迁移提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }

    if (schemaVersion.toInt() == 30) {
        if (!validateLegacyAudioFormats(database, errorMessage, false) || !execute(QStringLiteral("PRAGMA user_version=31"))) {
            rollback(); return false;
        }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("语音来源迁移提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }

    if (schemaVersion.toInt() == 29) {
        if (!validateLegacyAudioFormats(database, errorMessage) || !execute(QStringLiteral("PRAGMA user_version=30"))) {
            rollback(); return false;
        }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("声音采样格式迁移提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }

    if (schemaVersion.toInt() == 28) {
        if (!migrateDialogueMediaLinks(database, errorMessage) || !execute(QStringLiteral("PRAGMA user_version=29"))) {
            rollback(); return false;
        }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("对白媒体关联迁移提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }

    if (schemaVersion.toInt() == 27) {
        if (!createVoiceAuthorizationTable(database, errorMessage) || !execute(QStringLiteral("PRAGMA user_version=28"))) {
            rollback(); return false;
        }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("声音授权迁移提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }

    if (schemaVersion.toInt() == 26) {
        if (!createSoundCueTable(database, errorMessage) || !migrateAudioPositions(database, errorMessage)
            || !execute(QStringLiteral("PRAGMA user_version=27"))) { rollback(); return false; }
        if (!database.commit()) {
            assignError(errorMessage, QStringLiteral("声音条目迁移提交失败。")); rollback(); return false;
        }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }

    if (schemaVersion.toInt() == 25) {
        // 先按当前解码器校验补齐后的旧记录，再更新原库，避免损坏字段在迁移后才被发现。
        QSqlQuery rows(database);
        if (!rows.exec(QStringLiteral("SELECT line_id,episode_id,data_json FROM dialogue_lines"))) {
            assignError(errorMessage, QStringLiteral("无法读取旧版对白记录，原数据已保留。")); rollback(); return false;
        }
        while (rows.next()) {
            const auto document = QJsonDocument::fromJson(rows.value(2).toString().toUtf8());
            auto value = document.object().toVariantMap();
            const bool conflicting = value.contains("audioCandidates");
            value.insert("audioCandidates", QVariantList{});
            DialogueLineDraft line;
            if (!document.isObject() || conflicting || !decodeDialogueLine(value, &line, errorMessage)
                || line.id != rows.value(0).toString() || line.episodeId != rows.value(1).toString()) {
                assignError(errorMessage, QStringLiteral("旧版对白记录已损坏或包含未知音频字段，原数据已保留。"));
                rows.finish(); rollback(); return false;
            }
        }
        if (rows.lastError().isValid()) { rows.finish(); rollback(); return false; }
        rows.finish();
        if (!execute(QStringLiteral("UPDATE dialogue_lines SET data_json=json_set(data_json,'$.audioCandidates',json('[]'))"))
            || !execute(QStringLiteral("PRAGMA user_version=26")) || !database.commit()) {
            assignError(errorMessage, QStringLiteral("对白音频候选迁移失败，原数据已保留。"));
            rollback();
            return false;
        }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }

    if (schemaVersion.toInt() == 24) {
        if (!createDialogueLineTable(database, errorMessage)
            || !execute(QStringLiteral("PRAGMA user_version=25"))) {
            rollback();
            return false;
        }
        if (!database.commit()) {
            assignError(errorMessage, QStringLiteral("逐句对白迁移提交失败。"));
            rollback();
            return false;
        }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }

    if (schemaVersion.toInt() == 23) {
        if (!createVoiceProfileTable(database, errorMessage)
            || !execute(QStringLiteral("PRAGMA user_version=24"))) {
            rollback();
            return false;
        }
        if (!database.commit()) {
            assignError(errorMessage, QStringLiteral("角色声音设定迁移提交失败。"));
            rollback();
            return false;
        }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }

    if (schemaVersion.toInt() == 22) {
        if (!execute(QStringLiteral(
                "CREATE TABLE media_assets_v23("
                "asset_id TEXT PRIMARY KEY, "
                "media_type TEXT NOT NULL CHECK(media_type IN ('video','audio','subtitle')), "
                "source_name TEXT NOT NULL, relative_path TEXT NOT NULL UNIQUE, format TEXT NOT NULL, "
                "sha256 TEXT NOT NULL, file_size INTEGER NOT NULL CHECK(file_size > 0), "
                "source_type TEXT NOT NULL CHECK(source_type IN ('imported','generated')), "
                "rights_status TEXT NOT NULL CHECK(rights_status IN "
                "('unknown','pending','authorized','restricted','unusable')), "
                "created_at TEXT NOT NULL)"))
            || !execute(QStringLiteral(
                "INSERT INTO media_assets_v23 SELECT asset_id, media_type, source_name, "
                "relative_path, format, sha256, file_size, source_type, rights_status, created_at "
                "FROM media_assets"))
            || !execute(QStringLiteral(
                "CREATE TABLE shot_media_assets_v23("
                "shot_id TEXT NOT NULL REFERENCES shots(shot_id) ON DELETE CASCADE, "
                "asset_id TEXT NOT NULL REFERENCES media_assets_v23(asset_id) ON DELETE CASCADE, "
                "usage TEXT NOT NULL CHECK(usage IN "
                "('picture','video_reference','video_candidate','dialogue','narration','sound_effect','music',"
                "'ambience','audio_other','subtitle','subtitle_reference')), "
                "position INTEGER NOT NULL CHECK(position >= 0), "
                "PRIMARY KEY(shot_id, asset_id), UNIQUE(shot_id, position))"))
            || !execute(QStringLiteral(
                "INSERT INTO shot_media_assets_v23 SELECT shot_id, asset_id, usage, position "
                "FROM shot_media_assets"))
            || !execute(QStringLiteral("DROP TABLE shot_media_assets"))
            || !execute(QStringLiteral("DROP TABLE media_assets"))
            || !execute(QStringLiteral("ALTER TABLE media_assets_v23 RENAME TO media_assets"))
            || !execute(QStringLiteral("ALTER TABLE shot_media_assets_v23 RENAME TO shot_media_assets"))
            || !execute(QStringLiteral(
                "CREATE INDEX media_assets_type ON media_assets(media_type, asset_id)"))
            || !execute(QStringLiteral(
                "CREATE INDEX shot_media_assets_asset ON shot_media_assets(asset_id, shot_id)"))
            || !execute(QStringLiteral("PRAGMA user_version=23"))) {
            rollback();
            return false;
        }
        if (!database.commit()) {
            assignError(errorMessage, QStringLiteral("生成媒体素材迁移提交失败。"));
            rollback();
            return false;
        }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }

    if (schemaVersion.toInt() == 21) {
        if (!execute(createMediaAssetsTable())
            || !execute(createShotMediaAssetsTable())
            || !execute(QStringLiteral("CREATE INDEX media_assets_type ON media_assets(media_type, asset_id)"))
            || !execute(QStringLiteral("CREATE INDEX shot_media_assets_asset ON shot_media_assets(asset_id, shot_id)"))
            || !execute(QStringLiteral("PRAGMA user_version=22"))) {
            rollback();
            return false;
        }
        if (!database.commit()) {
            assignError(errorMessage, QStringLiteral("镜头媒体素材迁移提交失败。"));
            rollback();
            return false;
        }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }

    if (schemaVersion.toInt() == 20) {
        if (!execute(shotDesignCandidatesMigration())
            || !execute(QStringLiteral("PRAGMA user_version=21"))) {
            rollback();
            return false;
        }
        if (!database.commit()) {
            assignError(errorMessage, QStringLiteral("镜头设计候选迁移提交失败。"));
            rollback();
            return false;
        }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }

    if (schemaVersion.toInt() == 19) {
        if (!execute(shotWorkflowMigration()) || !execute(QStringLiteral("PRAGMA user_version=20"))) {
            rollback();
            return false;
        }
        if (!database.commit()) {
            assignError(errorMessage, QStringLiteral("镜头制作进度迁移提交失败。"));
            rollback();
            return false;
        }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }
    if (schemaVersion.toInt() == 18) {
        if (!execute(QStringLiteral("ALTER TABLE visual_references ADD COLUMN assets_json TEXT NOT NULL DEFAULT '[]'"))
            || !execute(QStringLiteral("PRAGMA user_version=19"))) { rollback(); return false; }
        if (!database.commit()) { assignError(errorMessage, QStringLiteral("图片来源迁移提交失败。")); rollback(); return false; }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }
    // v17 到 v18 建立场次设定关系，并保留原有影响复核记录。
    if (schemaVersion.toInt() == 17) {
        if (!migrateSceneReferenceSchema(database, errorMessage)
            || !execute(QStringLiteral("PRAGMA user_version=18"))) {
            rollback();
            return false;
        }
        if (!database.commit()) {
            assignError(errorMessage, QStringLiteral("无法提交场次设定关联迁移。"));
            rollback();
            return false;
        }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }

    // v16 到 v17 增加手工场次信息；旧作品保持所有字段待决定。
    if (schemaVersion.toInt() == 16) {
        if (!execute(QStringLiteral("ALTER TABLE scenes ADD COLUMN breakdown_json TEXT NOT NULL DEFAULT '{}'"))
            || !execute(QStringLiteral("PRAGMA user_version=17"))) {
            rollback();
            return false;
        }
        if (!database.commit()) {
            assignError(errorMessage, QStringLiteral("无法提交场次信息迁移。"));
            rollback();
            return false;
        }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }

    // v15 到 v16 保留既有复核记录，增加有意变化及其独立理由。
    if (schemaVersion.toInt() == 15) {
        if (!migrateQualityReviewTable(database, errorMessage)
            || !execute(QStringLiteral("PRAGMA user_version=16"))) {
            rollback();
            return false;
        }
        if (!database.commit()) {
            assignError(errorMessage, QStringLiteral("无法提交质量复核记录迁移。"));
            rollback();
            return false;
        }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }

    // v14 到 v15 补充专业镜头字段；空对象保持旧镜头的未决定状态。
    if (schemaVersion.toInt() == 14) {
        if (!execute(QStringLiteral("ALTER TABLE shots ADD COLUMN design_json TEXT NOT NULL DEFAULT '{}'"))
            || !execute(QStringLiteral("PRAGMA user_version=15"))) {
            rollback();
            return false;
        }
        if (!database.commit()) {
            assignError(errorMessage, QStringLiteral("无法提交镜头设计字段迁移。"));
            rollback();
            return false;
        }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }

    // v13 到 v14 增加导入原件及人工校正记录，沿用迁移前一致性备份。
    if (schemaVersion.toInt() == 13) {
        if (!documents::createImportTable(database, errorMessage)
            || !execute(QStringLiteral("PRAGMA user_version=14"))) {
            rollback();
            return false;
        }
        if (!database.commit()) {
            assignError(errorMessage, QStringLiteral("无法提交文档导入记录迁移。"));
            rollback();
            return false;
        }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }

    if (schemaVersion.toInt() == 12) {
        if (!execute(QStringLiteral(
                "CREATE TABLE ai_generation_tasks ("
                "task_id TEXT PRIMARY KEY, operation TEXT NOT NULL, "
                "target_type TEXT NOT NULL, target_id TEXT NOT NULL DEFAULT '', "
                "target_title TEXT NOT NULL DEFAULT '', service_id TEXT NOT NULL, "
                "service_name TEXT NOT NULL, endpoint TEXT NOT NULL, model TEXT NOT NULL, "
                "status TEXT NOT NULL, context_manifest_json TEXT NOT NULL DEFAULT '{}', "
                "system_instruction TEXT NOT NULL DEFAULT '', request_text TEXT NOT NULL, "
                "candidate_text TEXT NOT NULL DEFAULT '', error_category TEXT NOT NULL DEFAULT '', "
                "error_message TEXT NOT NULL DEFAULT '', usage_json TEXT NOT NULL DEFAULT '{}', "
                "created_at TEXT NOT NULL, updated_at TEXT NOT NULL)"))
            || !execute(QStringLiteral(
                "CREATE INDEX ai_generation_tasks_updated "
                "ON ai_generation_tasks(updated_at DESC, task_id)"))
            || !execute(QStringLiteral("PRAGMA user_version=13"))) {
            rollback();
            return false;
        }
        if (!database.commit()) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法提交 AI 任务记录迁移"),
                                        database.lastError()));
            rollback();
            return false;
        }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }

    // v11 到 v12 区分普通复核与需要说明理由的有意例外。
    if (schemaVersion.toInt() == 11) {
        if (!execute(QStringLiteral(
                "CREATE TABLE story_impact_findings_v12 ("
                "impact_id TEXT PRIMARY KEY, source_item_id TEXT NOT NULL, "
                "source_item_name TEXT NOT NULL, change_summary TEXT NOT NULL, "
                "target_type TEXT NOT NULL CHECK(target_type IN "
                "('script_block', 'episode', 'unassessed', 'unsupported_asset', 'shot', "
                "'visual_reference')), "
                "episode_id TEXT NOT NULL DEFAULT '', episode_title TEXT NOT NULL DEFAULT '', "
                "scene_id TEXT NOT NULL DEFAULT '', scene_title TEXT NOT NULL DEFAULT '', "
                "script_block_id TEXT NOT NULL DEFAULT '', block_type TEXT NOT NULL DEFAULT '', "
                "shot_id TEXT NOT NULL DEFAULT '', shot_title TEXT NOT NULL DEFAULT '', "
                "visual_reference_id TEXT NOT NULL DEFAULT '', "
                "visual_reference_title TEXT NOT NULL DEFAULT '', "
                "evidence TEXT NOT NULL DEFAULT '', "
                "assessment_status TEXT NOT NULL CHECK(assessment_status IN "
                "('located', 'unassessed')), "
                "review_status TEXT NOT NULL CHECK(review_status IN "
                "('open', 'reviewed', 'intentional')), "
                "reason TEXT NOT NULL DEFAULT '', created_at TEXT NOT NULL, "
                "updated_at TEXT NOT NULL)"))
            || !execute(QStringLiteral(
                "INSERT INTO story_impact_findings_v12(impact_id, source_item_id, "
                "source_item_name, change_summary, target_type, episode_id, episode_title, "
                "scene_id, scene_title, script_block_id, block_type, shot_id, shot_title, "
                "visual_reference_id, visual_reference_title, evidence, assessment_status, "
                "review_status, reason, created_at, updated_at) "
                "SELECT impact_id, source_item_id, source_item_name, change_summary, "
                "target_type, episode_id, episode_title, scene_id, scene_title, "
                "script_block_id, block_type, shot_id, shot_title, visual_reference_id, "
                "visual_reference_title, evidence, assessment_status, review_status, "
                "reason, created_at, updated_at FROM story_impact_findings"))
            || !execute(QStringLiteral("DROP TABLE story_impact_findings"))
            || !execute(QStringLiteral(
                "ALTER TABLE story_impact_findings_v12 RENAME TO story_impact_findings"))
            || !execute(QStringLiteral(
                "CREATE INDEX story_impact_source_created "
                "ON story_impact_findings(source_item_id, created_at)"))
            || !execute(QStringLiteral("PRAGMA user_version=12"))) {
            rollback();
            return false;
        }
        if (!database.commit()) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法提交复核状态迁移"),
                                        database.lastError()));
            rollback();
            return false;
        }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }

    // v10 到 v11 只增加镜头/文字参考关系，并为旧影响记录补充定位字段。
    if (schemaVersion.toInt() == 10) {
        if (!execute(QStringLiteral(
                "CREATE TABLE shots ("
                "shot_id TEXT PRIMARY KEY, "
                "episode_id TEXT NOT NULL REFERENCES episodes(episode_id) ON DELETE CASCADE, "
                "scene_id TEXT NOT NULL REFERENCES scenes(scene_id) ON DELETE CASCADE, "
                "position INTEGER NOT NULL CHECK(position >= 0), "
                "title TEXT NOT NULL, description TEXT NOT NULL DEFAULT '', "
                "content_status TEXT NOT NULL CHECK(content_status IN "
                "('draft', 'confirmed', 'suggestion')))"))
            || !execute(QStringLiteral(
                "CREATE INDEX shots_episode_position ON shots(episode_id, position, shot_id)"))
            || !execute(QStringLiteral(
                "CREATE TABLE shot_script_blocks ("
                "shot_id TEXT NOT NULL REFERENCES shots(shot_id) ON DELETE CASCADE, "
                "block_id TEXT NOT NULL REFERENCES script_blocks(block_id) ON DELETE CASCADE, "
                "PRIMARY KEY(shot_id, block_id))"))
            || !execute(QStringLiteral(
                "CREATE TABLE shot_bible_items ("
                "shot_id TEXT NOT NULL REFERENCES shots(shot_id) ON DELETE CASCADE, "
                "item_id TEXT NOT NULL REFERENCES bible_items(item_id) ON DELETE CASCADE, "
                "PRIMARY KEY(shot_id, item_id))"))
            || !execute(QStringLiteral(
                "CREATE TABLE visual_references ("
                "reference_id TEXT PRIMARY KEY, "
                "episode_id TEXT NOT NULL REFERENCES episodes(episode_id) ON DELETE CASCADE, "
                "title TEXT NOT NULL, description TEXT NOT NULL DEFAULT '', "
                "usage TEXT NOT NULL, "
                "scene_id TEXT NOT NULL REFERENCES scenes(scene_id) ON DELETE CASCADE, "
                "created_at TEXT NOT NULL, updated_at TEXT NOT NULL)"))
            || !execute(QStringLiteral(
                "CREATE TABLE visual_reference_shots ("
                "reference_id TEXT NOT NULL REFERENCES visual_references(reference_id) "
                "ON DELETE CASCADE, "
                "shot_id TEXT NOT NULL REFERENCES shots(shot_id) ON DELETE CASCADE, "
                "PRIMARY KEY(reference_id, shot_id))"))
            || !execute(QStringLiteral(
                "CREATE TABLE visual_reference_bible_items ("
                "reference_id TEXT NOT NULL REFERENCES visual_references(reference_id) "
                "ON DELETE CASCADE, "
                "item_id TEXT NOT NULL REFERENCES bible_items(item_id) ON DELETE CASCADE, "
                "PRIMARY KEY(reference_id, item_id))"))
            || !execute(QStringLiteral(
                "CREATE TABLE story_impact_findings_v11 ("
                "impact_id TEXT PRIMARY KEY, source_item_id TEXT NOT NULL, "
                "source_item_name TEXT NOT NULL, change_summary TEXT NOT NULL, "
                "target_type TEXT NOT NULL CHECK(target_type IN "
                "('script_block', 'episode', 'unassessed', 'unsupported_asset', 'shot', "
                "'visual_reference')), "
                "episode_id TEXT NOT NULL DEFAULT '', episode_title TEXT NOT NULL DEFAULT '', "
                "scene_id TEXT NOT NULL DEFAULT '', scene_title TEXT NOT NULL DEFAULT '', "
                "script_block_id TEXT NOT NULL DEFAULT '', block_type TEXT NOT NULL DEFAULT '', "
                "shot_id TEXT NOT NULL DEFAULT '', shot_title TEXT NOT NULL DEFAULT '', "
                "visual_reference_id TEXT NOT NULL DEFAULT '', "
                "visual_reference_title TEXT NOT NULL DEFAULT '', "
                "evidence TEXT NOT NULL DEFAULT '', "
                "assessment_status TEXT NOT NULL CHECK(assessment_status IN "
                "('located', 'unassessed')), "
                "review_status TEXT NOT NULL CHECK(review_status IN ('open', 'intentional')), "
                "reason TEXT NOT NULL DEFAULT '', created_at TEXT NOT NULL, "
                "updated_at TEXT NOT NULL)"))
            || !execute(QStringLiteral(
                "INSERT INTO story_impact_findings_v11(impact_id, source_item_id, "
                "source_item_name, change_summary, target_type, episode_id, episode_title, "
                "scene_id, scene_title, script_block_id, block_type, evidence, "
                "assessment_status, review_status, reason, created_at, updated_at) "
                "SELECT impact_id, source_item_id, source_item_name, change_summary, "
                "target_type, episode_id, episode_title, scene_id, scene_title, "
                "script_block_id, block_type, evidence, assessment_status, review_status, "
                "reason, created_at, updated_at FROM story_impact_findings"))
            || !execute(QStringLiteral("DROP TABLE story_impact_findings"))
            || !execute(QStringLiteral(
                "ALTER TABLE story_impact_findings_v11 RENAME TO story_impact_findings"))
            || !execute(QStringLiteral(
                "CREATE INDEX story_impact_source_created "
                "ON story_impact_findings(source_item_id, created_at)"))
            || !execute(QStringLiteral("PRAGMA user_version=11"))) {
            rollback();
            return false;
        }
        if (!database.commit()) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法提交镜头与视觉参考迁移"),
                                        database.lastError()));
            rollback();
            return false;
        }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }

    if (schemaVersion.toInt() == 9) {
        if (!execute(QStringLiteral(
                "ALTER TABLE project_info ADD COLUMN archived INTEGER NOT NULL DEFAULT 0 "
                "CHECK(archived IN (0, 1))"))
            || !execute(QStringLiteral("PRAGMA user_version=10"))) {
            rollback();
            return false;
        }
        if (!database.commit()) {
            assignError(errorMessage, databaseFailure(QStringLiteral("无法提交归档状态迁移"),
                                                      database.lastError()));
            rollback();
            return false;
        }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }

    if (schemaVersion.toInt() == 8) {
        if (!execute(QStringLiteral(
                "CREATE TABLE story_impact_findings ("
                "impact_id TEXT PRIMARY KEY, "
                "source_item_id TEXT NOT NULL, source_item_name TEXT NOT NULL, "
                "change_summary TEXT NOT NULL, "
                "target_type TEXT NOT NULL CHECK(target_type IN "
                "('script_block', 'episode', 'unassessed', 'unsupported_asset')), "
                "episode_id TEXT NOT NULL DEFAULT '', episode_title TEXT NOT NULL DEFAULT '', "
                "scene_id TEXT NOT NULL DEFAULT '', scene_title TEXT NOT NULL DEFAULT '', "
                "script_block_id TEXT NOT NULL DEFAULT '', block_type TEXT NOT NULL DEFAULT '', "
                "evidence TEXT NOT NULL DEFAULT '', "
                "assessment_status TEXT NOT NULL CHECK(assessment_status IN "
                "('located', 'unassessed')), "
                "review_status TEXT NOT NULL CHECK(review_status IN ('open', 'intentional')), "
                "reason TEXT NOT NULL DEFAULT '', created_at TEXT NOT NULL, "
                "updated_at TEXT NOT NULL)"))
            || !execute(QStringLiteral(
                "CREATE INDEX story_impact_source_created "
                "ON story_impact_findings(source_item_id, created_at)"))
            || !execute(QStringLiteral("PRAGMA user_version=9"))) {
            rollback();
            return false;
        }
        if (!database.commit()) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法提交作品数据库迁移"),
                                        database.lastError()));
            rollback();
            return false;
        }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }

    if (schemaVersion.toInt() == 7) {
        if (!execute(QStringLiteral(
                "ALTER TABLE scenes ADD COLUMN goal TEXT NOT NULL DEFAULT ''"))
            || !execute(QStringLiteral(
                "ALTER TABLE scenes ADD COLUMN conflict_or_turn TEXT NOT NULL DEFAULT ''"))
            || !execute(QStringLiteral(
                "ALTER TABLE scenes ADD COLUMN target_duration_seconds INTEGER NOT NULL DEFAULT 0 "
                "CHECK(target_duration_seconds BETWEEN 0 AND 86400)"))
            || !execute(QStringLiteral(
                "CREATE TABLE quality_finding_reviews ("
                "finding_id TEXT PRIMARY KEY, "
                "status TEXT NOT NULL CHECK(status IN ('ignored', 'addressed')), "
                "updated_at TEXT NOT NULL)"))
            || !execute(QStringLiteral("PRAGMA user_version=8"))) {
            rollback();
            return false;
        }
        if (!database.commit()) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法提交作品数据库迁移"),
                                        database.lastError()));
            rollback();
            return false;
        }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }

    if (schemaVersion.toInt() == 6) {
        if (!execute(QStringLiteral(
                "CREATE TABLE script_versions ("
                "version_id TEXT PRIMARY KEY, "
                "episode_id TEXT NOT NULL REFERENCES episodes(episode_id) ON DELETE CASCADE, "
                "language TEXT NOT NULL, "
                "version_type TEXT NOT NULL CHECK(version_type IN "
                "('original', 'translation', 'generated_candidate', 'user_edit', "
                "'confirmed', 'archived')), "
                "content_status TEXT NOT NULL CHECK(content_status IN "
                "('draft', 'confirmed', 'archived', 'candidate')), "
                "source_version_id TEXT REFERENCES script_versions(version_id) ON DELETE SET NULL, "
                "script_blocks_json TEXT NOT NULL, "
                "created_at TEXT NOT NULL, updated_at TEXT NOT NULL)"))
            || !execute(QStringLiteral(
                "CREATE INDEX script_versions_episode_created "
                "ON script_versions(episode_id, created_at, version_id)"))
            || !execute(QStringLiteral("PRAGMA user_version=7"))) {
            rollback();
            return false;
        }
        if (!database.commit()) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法提交作品数据库迁移"),
                                        database.lastError()));
            rollback();
            return false;
        }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }

    if (schemaVersion.toInt() == 5) {
        if (!execute(QStringLiteral(
                "ALTER TABLE creative_brief ADD COLUMN story_development_json "
                "TEXT NOT NULL DEFAULT '{}'"))
            || !execute(QStringLiteral(
                "ALTER TABLE episode_brief ADD COLUMN story_development_json "
                "TEXT NOT NULL DEFAULT '{}'"))
            || !execute(QStringLiteral(
                "CREATE TABLE script_blocks ("
                "block_id TEXT PRIMARY KEY, "
                "episode_id TEXT NOT NULL REFERENCES episodes(episode_id) ON DELETE CASCADE, "
                "scene_id TEXT REFERENCES scenes(scene_id) ON DELETE SET NULL, "
                "position INTEGER NOT NULL, "
                "block_type TEXT NOT NULL CHECK(block_type IN "
                "('unstructured_text', 'scene_heading', 'scene_description', 'action', "
                "'character', 'dialogue', 'parenthetical', 'narration', 'voice_over', "
                "'sound_effect', 'music', 'transition')), "
                "content TEXT NOT NULL DEFAULT '', "
                "content_status TEXT NOT NULL DEFAULT 'draft' "
                "CHECK(content_status IN ('draft', 'confirmed', 'suggestion')), "
                "created_at TEXT NOT NULL, updated_at TEXT NOT NULL)"))
            || !execute(QStringLiteral(
                "CREATE INDEX script_blocks_episode_position "
                "ON script_blocks(episode_id, position, block_id)"))) {
            rollback();
            return false;
        }

        const QString migratedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
        QSqlQuery legacyScripts(database);
        if (!legacyScripts.exec(QStringLiteral(
                "SELECT episode_id, content FROM episode_script_draft ORDER BY episode_id"))) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法读取待迁移的剧本正文"),
                                        legacyScripts.lastError()));
            rollback();
            return false;
        }
        while (legacyScripts.next()) {
            ScriptBlockDraft block;
            block.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            block.blockType = QStringLiteral("unstructured_text");
            block.text = legacyScripts.value(1).toString();
            QSqlQuery insert(database);
            insert.prepare(QStringLiteral(
                "INSERT INTO script_blocks(block_id, episode_id, scene_id, position, block_type, "
                "content, content_status, created_at, updated_at) "
                "VALUES(?, ?, NULL, 0, ?, ?, 'draft', ?, ?)"));
            insert.addBindValue(block.id);
            insert.addBindValue(legacyScripts.value(0).toString());
            insert.addBindValue(block.blockType);
            insert.addBindValue(block.text);
            insert.addBindValue(migratedAt);
            insert.addBindValue(migratedAt);
            if (!insert.exec()) {
                assignError(errorMessage,
                            databaseFailure(QStringLiteral("无法保留旧剧本文本"),
                                            insert.lastError()));
                rollback();
                return false;
            }
            QSqlQuery history(database);
            history.prepare(QStringLiteral(
                "INSERT INTO content_history(revision_id, scope_type, scope_id, created_at, "
                "summary, snapshot_json) VALUES(?, 'script_block', ?, ?, ?, ?)"));
            history.addBindValue(QUuid::createUuid().toString(QUuid::WithoutBraces));
            history.addBindValue(block.id);
            history.addBindValue(migratedAt);
            history.addBindValue(QStringLiteral("旧版剧本文本迁移基线"));
            history.addBindValue(jsonText(scriptBlockSnapshot(block)));
            if (!history.exec()) {
                assignError(errorMessage,
                            databaseFailure(QStringLiteral("无法建立剧本段落迁移历史"),
                                            history.lastError()));
                rollback();
                return false;
            }
        }

        QSqlQuery existingScenes(database);
        if (!existingScenes.exec(QStringLiteral(
                "SELECT scene_id, episode_id, position, title, content_status "
                "FROM scenes ORDER BY episode_id, position, scene_id"))) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法读取待迁移的场次"),
                                        existingScenes.lastError()));
            rollback();
            return false;
        }
        while (existingScenes.next()) {
            SceneDraft scene;
            scene.id = existingScenes.value(0).toString();
            scene.sortOrder = existingScenes.value(2).toInt();
            scene.title = existingScenes.value(3).toString();
            scene.contentStatus = existingScenes.value(4).toString();
            QSqlQuery history(database);
            history.prepare(QStringLiteral(
                "INSERT INTO content_history(revision_id, scope_type, scope_id, created_at, "
                "summary, snapshot_json) VALUES(?, 'scene', ?, ?, ?, ?)"));
            history.addBindValue(QUuid::createUuid().toString(QUuid::WithoutBraces));
            history.addBindValue(scene.id);
            history.addBindValue(migratedAt);
            history.addBindValue(QStringLiteral("现有场次迁移基线"));
            history.addBindValue(jsonText(sceneSnapshot(scene)));
            if (!history.exec()) {
                assignError(errorMessage,
                            databaseFailure(QStringLiteral("无法建立场次迁移历史"),
                                            history.lastError()));
                rollback();
                return false;
            }
        }

        if (!execute(QStringLiteral("PRAGMA user_version=6"))) {
            rollback();
            return false;
        }
        if (!database.commit()) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法提交作品数据库迁移"),
                                        database.lastError()));
            rollback();
            return false;
        }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }

    if (schemaVersion.toInt() == 4) {
        if (!execute(QStringLiteral(
                "CREATE TABLE bible_items_v5 ("
                "item_id TEXT PRIMARY KEY, "
                "item_type TEXT NOT NULL CHECK(item_type IN "
                "('project_position', 'story_rule', 'era', 'character', 'location', "
                "'relationship', 'prop', 'visual_tone', 'continuity_fact')), "
                "name TEXT NOT NULL, description TEXT NOT NULL DEFAULT '', "
                "content_status TEXT NOT NULL DEFAULT 'draft' "
                "CHECK(content_status IN ('draft', 'confirmed')), "
                "certainty_status TEXT NOT NULL DEFAULT 'provisional' "
                "CHECK(certainty_status IN ('confirmed', 'provisional', 'undecided', 'immutable')), "
                "details_json TEXT NOT NULL DEFAULT '{}', "
                "references_json TEXT NOT NULL DEFAULT '[]', "
                "created_at TEXT NOT NULL, updated_at TEXT NOT NULL)"))
            || !execute(QStringLiteral(
                "INSERT INTO bible_items_v5(item_id, item_type, name, description, "
                "content_status, certainty_status, details_json, references_json, "
                "created_at, updated_at) "
                "SELECT item_id, item_type, name, description, content_status, "
                "CASE content_status WHEN 'confirmed' THEN 'confirmed' ELSE 'provisional' END, "
                "'{}', '[]', created_at, updated_at FROM bible_items"))
            || !execute(QStringLiteral(
                "CREATE TABLE episode_bible_items_v5 ("
                "episode_id TEXT NOT NULL REFERENCES episodes(episode_id) ON DELETE CASCADE, "
                "item_id TEXT NOT NULL REFERENCES bible_items_v5(item_id) ON DELETE CASCADE, "
                "created_at TEXT NOT NULL, PRIMARY KEY(episode_id, item_id))"))
            || !execute(QStringLiteral(
                "INSERT INTO episode_bible_items_v5(episode_id, item_id, created_at) "
                "SELECT episode_id, item_id, created_at FROM episode_bible_items"))
            || !execute(QStringLiteral("DROP TABLE episode_bible_items"))
            || !execute(QStringLiteral("DROP TABLE bible_items"))
            || !execute(QStringLiteral("ALTER TABLE bible_items_v5 RENAME TO bible_items"))
            || !execute(QStringLiteral(
                "ALTER TABLE episode_bible_items_v5 RENAME TO episode_bible_items"))
            || !execute(QStringLiteral(
                "CREATE UNIQUE INDEX bible_items_type_name "
                "ON bible_items(item_type, name COLLATE NOCASE)"))) {
            rollback();
            return false;
        }

        QSqlQuery existingItems(database);
        if (!existingItems.exec(QStringLiteral(
                "SELECT item_id, item_type, name, description, content_status "
                "FROM bible_items ORDER BY item_id"))) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法为现有设定建立迁移历史"),
                                        existingItems.lastError()));
            rollback();
            return false;
        }
        const QString migratedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
        while (existingItems.next()) {
            BibleItemDraft item;
            item.id = existingItems.value(0).toString();
            item.itemType = existingItems.value(1).toString();
            item.name = existingItems.value(2).toString();
            item.description = existingItems.value(3).toString();
            item.contentStatus = existingItems.value(4).toString();
            item.certaintyStatus = item.contentStatus == QStringLiteral("confirmed")
                                       ? QStringLiteral("confirmed")
                                       : QStringLiteral("provisional");
            QSqlQuery history(database);
            history.prepare(QStringLiteral(
                "INSERT INTO content_history(revision_id, scope_type, scope_id, created_at, "
                "summary, snapshot_json) VALUES(?, 'bible_item', ?, ?, ?, ?)"));
            history.addBindValue(QUuid::createUuid().toString(QUuid::WithoutBraces));
            history.addBindValue(item.id);
            history.addBindValue(migratedAt);
            history.addBindValue(QStringLiteral("创作圣经设定迁移基线"));
            history.addBindValue(jsonText(bibleItemSnapshot(item)));
            if (!history.exec()) {
                assignError(errorMessage,
                            databaseFailure(QStringLiteral("无法保存创作圣经迁移历史"),
                                            history.lastError()));
                rollback();
                return false;
            }
        }
        if (!execute(QStringLiteral("PRAGMA user_version=5"))) {
            rollback();
            return false;
        }
        if (!database.commit()) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法提交作品数据库迁移"),
                                        database.lastError()));
            rollback();
            return false;
        }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }

    if (schemaVersion.toInt() == 3) {
        if (!execute(QStringLiteral(
                "CREATE TABLE bible_items ("
                "item_id TEXT PRIMARY KEY, "
                "item_type TEXT NOT NULL CHECK(item_type IN ('character', 'location')), "
                "name TEXT NOT NULL, description TEXT NOT NULL DEFAULT '', "
                "content_status TEXT NOT NULL DEFAULT 'draft' "
                "CHECK(content_status IN ('draft', 'confirmed')), "
                "created_at TEXT NOT NULL, updated_at TEXT NOT NULL)"))
            || !execute(QStringLiteral(
                "CREATE UNIQUE INDEX bible_items_type_name "
                "ON bible_items(item_type, name COLLATE NOCASE)"))
            || !execute(QStringLiteral(
                "CREATE TABLE episode_bible_items ("
                "episode_id TEXT NOT NULL REFERENCES episodes(episode_id) ON DELETE CASCADE, "
                "item_id TEXT NOT NULL REFERENCES bible_items(item_id) ON DELETE CASCADE, "
                "created_at TEXT NOT NULL, PRIMARY KEY(episode_id, item_id))"))
            || !execute(QStringLiteral("PRAGMA user_version=4"))) {
            rollback();
            return false;
        }
        if (!database.commit()) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法提交作品数据库迁移"),
                                        database.lastError()));
            rollback();
            return false;
        }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }

    if (schemaVersion.toInt() == 2) {
        const QString episodeId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        QString scriptContent;
        {
            QSqlQuery scriptQuery(database);
            if (!scriptQuery.exec(QStringLiteral(
                    "SELECT content FROM script_draft WHERE singleton=1"))
                || !scriptQuery.next()) {
                assignError(errorMessage,
                            QStringLiteral("无法读取旧剧本草稿，原作品保持不变。"));
                rollback();
                return false;
            }
            scriptContent = scriptQuery.value(0).toString();
        }
        QSqlQuery projectTypeQuery(database);
        if (!projectTypeQuery.exec(QStringLiteral(
                "SELECT project_type FROM project_info WHERE singleton=1"))
            || !projectTypeQuery.next()) {
            assignError(errorMessage,
                        QStringLiteral("无法读取旧作品类型，原作品保持不变。"));
            rollback();
            return false;
        }
        const QString episodeTitle = projectTypeQuery.value(0).toString()
                                             == QStringLiteral("series")
                                         ? QStringLiteral("第 1 集")
                                         : QStringLiteral("短片");
        projectTypeQuery.finish();
        const QString now = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
        if (!execute(QStringLiteral(
                "ALTER TABLE project_info ADD COLUMN content_status TEXT NOT NULL "
                "DEFAULT 'draft'"))
            || !execute(QStringLiteral(
                "CREATE TABLE episodes ("
                "episode_id TEXT PRIMARY KEY, title TEXT NOT NULL, position INTEGER NOT NULL, "
                "content_status TEXT NOT NULL DEFAULT 'draft', created_at TEXT NOT NULL, "
                "updated_at TEXT NOT NULL)"))
            || !execute(QStringLiteral(
                "CREATE TABLE episode_brief ("
                "episode_id TEXT PRIMARY KEY REFERENCES episodes(episode_id) ON DELETE CASCADE, "
                "description TEXT NOT NULL DEFAULT '', genre TEXT NOT NULL DEFAULT '', "
                "theme TEXT NOT NULL DEFAULT '', target_audience TEXT NOT NULL DEFAULT '', "
                "tone TEXT NOT NULL DEFAULT '', target_duration TEXT NOT NULL DEFAULT '', "
                "language TEXT NOT NULL DEFAULT '中文', platform_direction TEXT NOT NULL DEFAULT '', "
                "required_elements TEXT NOT NULL DEFAULT '', "
                "forbidden_elements TEXT NOT NULL DEFAULT '')"))
            || !execute(QStringLiteral(
                "CREATE TABLE episode_script_draft ("
                "episode_id TEXT PRIMARY KEY REFERENCES episodes(episode_id) ON DELETE CASCADE, "
                "content TEXT NOT NULL DEFAULT '')"))
            || !execute(QStringLiteral(
                "CREATE TABLE scenes ("
                "scene_id TEXT PRIMARY KEY, "
                "episode_id TEXT NOT NULL REFERENCES episodes(episode_id) ON DELETE CASCADE, "
                "position INTEGER NOT NULL, title TEXT NOT NULL DEFAULT '', "
                "content_status TEXT NOT NULL DEFAULT 'draft')"))
            || !execute(QStringLiteral(
                "CREATE TABLE content_history ("
                "revision_id TEXT PRIMARY KEY, scope_type TEXT NOT NULL, scope_id TEXT NOT NULL, "
                "created_at TEXT NOT NULL, summary TEXT NOT NULL, snapshot_json TEXT NOT NULL)"))) {
            rollback();
            return false;
        }
        QSqlQuery episodeInsert(database);
        episodeInsert.prepare(QStringLiteral(
            "INSERT INTO episodes(episode_id, title, position, content_status, created_at, "
            "updated_at) VALUES(?, ?, 0, 'draft', ?, ?)"));
        episodeInsert.addBindValue(episodeId);
        episodeInsert.addBindValue(episodeTitle);
        episodeInsert.addBindValue(now);
        episodeInsert.addBindValue(now);
        if (!episodeInsert.exec()) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法建立兼容剧集"),
                                        episodeInsert.lastError()));
            rollback();
            return false;
        }
        QSqlQuery briefCopy(database);
        briefCopy.prepare(QStringLiteral(
            "INSERT INTO episode_brief(episode_id) VALUES(?)"));
        briefCopy.addBindValue(episodeId);
        QSqlQuery scriptCopy(database);
        scriptCopy.prepare(QStringLiteral(
            "INSERT INTO episode_script_draft(episode_id, content) VALUES(?, ?)"));
        scriptCopy.addBindValue(episodeId);
        scriptCopy.addBindValue(scriptContent);
        CreativeBrief migratedBrief;
        QSqlQuery projectBriefQuery(database);
        if (!projectBriefQuery.exec(QStringLiteral(
                "SELECT description, genre, theme, target_audience, tone, target_duration, "
                "language, platform_direction, required_elements, forbidden_elements "
                "FROM creative_brief WHERE singleton=1"))
            || !projectBriefQuery.next()) {
            assignError(errorMessage,
                        QStringLiteral("无法读取旧作品简报，原作品保持不变。"));
            rollback();
            return false;
        }
        migratedBrief.description = projectBriefQuery.value(0).toString();
        migratedBrief.genre = projectBriefQuery.value(1).toString();
        migratedBrief.theme = projectBriefQuery.value(2).toString();
        migratedBrief.targetAudience = projectBriefQuery.value(3).toString();
        migratedBrief.tone = projectBriefQuery.value(4).toString();
        migratedBrief.targetDuration = projectBriefQuery.value(5).toString();
        migratedBrief.language = projectBriefQuery.value(6).toString();
        migratedBrief.platformDirection = projectBriefQuery.value(7).toString();
        migratedBrief.requiredElements = projectBriefQuery.value(8).toString();
        migratedBrief.forbiddenElements = projectBriefQuery.value(9).toString();
        projectBriefQuery.finish();
        QSqlQuery projectIdQuery(database);
        if (!projectIdQuery.exec(QStringLiteral(
                "SELECT project_id FROM project_info WHERE singleton=1"))
            || !projectIdQuery.next()) {
            assignError(errorMessage,
                        QStringLiteral("无法读取旧作品身份，原作品保持不变。"));
            rollback();
            return false;
        }
        const QString migratedProjectId = projectIdQuery.value(0).toString();
        projectIdQuery.finish();
        EpisodeDraft migratedEpisode;
        migratedEpisode.id = episodeId;
        migratedEpisode.title = episodeTitle;
        migratedEpisode.scriptText = scriptContent;
        migratedEpisode.brief.language = QStringLiteral("中文");
        ProjectDraft migratedSnapshot;
        migratedSnapshot.brief = migratedBrief;
        migratedSnapshot.episodes.append(migratedEpisode);
        const auto addMigrationHistory = [&](const QString& scopeType,
                                             const QString& scopeId,
                                             const QString& summary,
                                             const QJsonObject& snapshot) {
            QSqlQuery historyQuery(database);
            historyQuery.prepare(QStringLiteral(
                "INSERT INTO content_history(revision_id, scope_type, scope_id, created_at, "
                "summary, snapshot_json) VALUES(?, ?, ?, ?, ?, ?)"));
            historyQuery.addBindValue(QUuid::createUuid().toString(QUuid::WithoutBraces));
            historyQuery.addBindValue(scopeType);
            historyQuery.addBindValue(scopeId);
            historyQuery.addBindValue(now);
            historyQuery.addBindValue(summary);
            historyQuery.addBindValue(jsonText(snapshot));
            if (historyQuery.exec()) {
                return true;
            }
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法建立迁移后的历史快照"),
                                        historyQuery.lastError()));
            return false;
        };
        if (!briefCopy.exec()) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法迁移旧单集简报"),
                                        briefCopy.lastError()));
            rollback();
            return false;
        }
        if (!scriptCopy.exec()) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法迁移旧单集剧本"),
                                        scriptCopy.lastError()));
            rollback();
            return false;
        }
        briefCopy.finish();
        scriptCopy.finish();
        if (!execute(QStringLiteral("DROP TABLE script_draft"))) {
            rollback();
            return false;
        }
        if (!addMigrationHistory(QStringLiteral("project"),
                                 migratedProjectId,
                                 QStringLiteral("旧作品迁移后的初始快照"),
                                 projectSnapshot(migratedSnapshot))
            || !addMigrationHistory(QStringLiteral("episode"), episodeId,
                                    QStringLiteral("旧剧本迁移后的初始快照"),
                                    episodeSnapshot(migratedEpisode))) {
            rollback();
            return false;
        }
        if (!execute(QStringLiteral("PRAGMA user_version=3"))) {
            rollback();
            return false;
        }
        if (!database.commit()) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法提交作品数据库迁移"),
                                        database.lastError()));
            rollback();
            return false;
        }
        return migrateProjectDatabase(database, projectPath, errorMessage);
    }

    if (!execute(QStringLiteral(
            "ALTER TABLE project_info ADD COLUMN updated_at TEXT NOT NULL DEFAULT ''"))
        || !execute(QStringLiteral("UPDATE project_info SET updated_at=created_at"))
        || !execute(QStringLiteral(
            "ALTER TABLE project_info ADD COLUMN project_type TEXT NOT NULL "
            "DEFAULT 'single_short'"))
        || !execute(QStringLiteral(
            "CREATE TABLE creative_brief ("
            "singleton INTEGER PRIMARY KEY CHECK(singleton = 1), "
            "description TEXT NOT NULL DEFAULT '', "
            "genre TEXT NOT NULL DEFAULT '', "
            "theme TEXT NOT NULL DEFAULT '', "
            "target_audience TEXT NOT NULL DEFAULT '', "
            "tone TEXT NOT NULL DEFAULT '', "
            "target_duration TEXT NOT NULL DEFAULT '', "
            "language TEXT NOT NULL DEFAULT '中文', "
            "platform_direction TEXT NOT NULL DEFAULT '', "
            "required_elements TEXT NOT NULL DEFAULT '', "
            "forbidden_elements TEXT NOT NULL DEFAULT '')"))
        || !execute(QStringLiteral(
            "INSERT INTO creative_brief(singleton, language) VALUES(1, '中文')"))
        || !execute(QStringLiteral(
            "CREATE TABLE script_draft ("
            "singleton INTEGER PRIMARY KEY CHECK(singleton = 1), "
            "content TEXT NOT NULL DEFAULT '')"))
        || !execute(QStringLiteral(
            "INSERT INTO script_draft(singleton, content) VALUES(1, '')"))
        || !execute(QStringLiteral("PRAGMA user_version=2"))) {
        rollback();
        return false;
    }
    if (!database.commit()) {
        assignError(errorMessage,
                    databaseFailure(QStringLiteral("无法提交作品数据库迁移"),
                                    database.lastError()));
        rollback();
        return false;
    }
    return migrateProjectDatabase(database, projectPath, errorMessage);
}

bool ProjectRepository::initializeProjectDatabase(QSqlDatabase& database,
                                                  const ProjectInfo& project,
                                                  const ProjectDraft& draft,
                                                  QString* errorMessage) const
{
    if (!database.transaction()) {
        assignError(errorMessage,
                    databaseFailure(QStringLiteral("无法开始初始化作品数据库"),
                                    database.lastError()));
        return false;
    }

    const auto execute = [&](const QString& statement) {
        QSqlQuery query(database);
        if (query.exec(statement)) {
            return true;
        }
        assignError(errorMessage,
                    databaseFailure(QStringLiteral("无法初始化作品数据库"), query.lastError()));
        return false;
    };
    const auto rollback = [&]() {
        if (database.rollback()) {
            return;
        }
        if (errorMessage != nullptr) {
            *errorMessage += QStringLiteral("；同时回滚失败：")
                             + database.lastError().text();
        }
    };

    if (!execute(QStringLiteral(
            "CREATE TABLE project_info ("
            "singleton INTEGER PRIMARY KEY CHECK(singleton = 1), "
            "project_id TEXT NOT NULL UNIQUE, "
            "name TEXT NOT NULL, "
            "created_at TEXT NOT NULL, "
            "updated_at TEXT NOT NULL, "
            "project_type TEXT NOT NULL DEFAULT 'single_short', "
            "content_status TEXT NOT NULL DEFAULT 'draft', "
            "archived INTEGER NOT NULL DEFAULT 0 CHECK(archived IN (0, 1)))"))) {
        rollback();
        return false;
    }
    {
        QSqlQuery insert(database);
        insert.prepare(QStringLiteral(
            "INSERT INTO project_info(singleton, project_id, name, created_at, updated_at, "
            "project_type) VALUES(1, ?, ?, ?, ?, ?)"));
        insert.addBindValue(project.id);
        insert.addBindValue(project.name);
        const QString timestamp = project.lastSavedAt.toString(Qt::ISODateWithMs);
        insert.addBindValue(timestamp);
        insert.addBindValue(timestamp);
        insert.addBindValue(project.projectType);
        if (!insert.exec()) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法保存作品基本信息"),
                                        insert.lastError()));
            rollback();
            return false;
        }
    }
    if (!execute(QStringLiteral(
            "CREATE TABLE creative_brief ("
            "singleton INTEGER PRIMARY KEY CHECK(singleton = 1), "
            "description TEXT NOT NULL DEFAULT '', "
            "genre TEXT NOT NULL DEFAULT '', "
            "theme TEXT NOT NULL DEFAULT '', "
            "target_audience TEXT NOT NULL DEFAULT '', "
            "tone TEXT NOT NULL DEFAULT '', "
            "target_duration TEXT NOT NULL DEFAULT '', "
            "language TEXT NOT NULL DEFAULT '中文', "
            "platform_direction TEXT NOT NULL DEFAULT '', "
            "required_elements TEXT NOT NULL DEFAULT '', "
            "forbidden_elements TEXT NOT NULL DEFAULT '', "
            "story_development_json TEXT NOT NULL DEFAULT '{}')"))) {
        rollback();
        return false;
    }
    {
        QSqlQuery insertBrief(database);
        insertBrief.prepare(QStringLiteral(
            "INSERT INTO creative_brief(singleton, description, genre, theme, target_audience, "
            "tone, target_duration, language, platform_direction, required_elements, "
            "forbidden_elements, story_development_json) "
            "VALUES(1, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"));
        insertBrief.addBindValue(draft.brief.description);
        insertBrief.addBindValue(draft.brief.genre);
        insertBrief.addBindValue(draft.brief.theme);
        insertBrief.addBindValue(draft.brief.targetAudience);
        insertBrief.addBindValue(draft.brief.tone);
        insertBrief.addBindValue(draft.brief.targetDuration);
        insertBrief.addBindValue(draft.brief.language);
        insertBrief.addBindValue(draft.brief.platformDirection);
        insertBrief.addBindValue(draft.brief.requiredElements);
        insertBrief.addBindValue(draft.brief.forbiddenElements);
        insertBrief.addBindValue(storyDevelopmentJson(draft.brief));
        if (!insertBrief.exec()) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法保存创作简报"),
                                        insertBrief.lastError()));
            rollback();
            return false;
        }
    }
    if (!execute(QStringLiteral(
            "CREATE TABLE episodes ("
            "episode_id TEXT PRIMARY KEY, title TEXT NOT NULL, position INTEGER NOT NULL, "
            "content_status TEXT NOT NULL DEFAULT 'draft', created_at TEXT NOT NULL, "
            "updated_at TEXT NOT NULL)"))
        || !execute(QStringLiteral(
            "CREATE TABLE episode_brief ("
            "episode_id TEXT PRIMARY KEY REFERENCES episodes(episode_id) ON DELETE CASCADE, "
            "description TEXT NOT NULL DEFAULT '', genre TEXT NOT NULL DEFAULT '', "
            "theme TEXT NOT NULL DEFAULT '', target_audience TEXT NOT NULL DEFAULT '', "
            "tone TEXT NOT NULL DEFAULT '', target_duration TEXT NOT NULL DEFAULT '', "
            "language TEXT NOT NULL DEFAULT '中文', platform_direction TEXT NOT NULL DEFAULT '', "
            "required_elements TEXT NOT NULL DEFAULT '', "
            "forbidden_elements TEXT NOT NULL DEFAULT '', "
            "story_development_json TEXT NOT NULL DEFAULT '{}')"))
        || !execute(QStringLiteral(
            "CREATE TABLE episode_script_draft ("
            "episode_id TEXT PRIMARY KEY REFERENCES episodes(episode_id) ON DELETE CASCADE, "
            "content TEXT NOT NULL DEFAULT '')"))
        || !execute(QStringLiteral(
            "CREATE TABLE scenes ("
            "scene_id TEXT PRIMARY KEY, "
            "episode_id TEXT NOT NULL REFERENCES episodes(episode_id) ON DELETE CASCADE, "
            "position INTEGER NOT NULL, title TEXT NOT NULL DEFAULT '', "
            "goal TEXT NOT NULL DEFAULT '', conflict_or_turn TEXT NOT NULL DEFAULT '', "
            "target_duration_seconds INTEGER NOT NULL DEFAULT 0 "
            "CHECK(target_duration_seconds BETWEEN 0 AND 86400), "
            "content_status TEXT NOT NULL DEFAULT 'draft')"))
        || !execute(QStringLiteral(
            "CREATE TABLE script_blocks ("
            "block_id TEXT PRIMARY KEY, "
            "episode_id TEXT NOT NULL REFERENCES episodes(episode_id) ON DELETE CASCADE, "
            "scene_id TEXT REFERENCES scenes(scene_id) ON DELETE SET NULL, "
            "position INTEGER NOT NULL, "
            "block_type TEXT NOT NULL CHECK(block_type IN "
            "('unstructured_text', 'scene_heading', 'scene_description', 'action', "
            "'character', 'dialogue', 'parenthetical', 'narration', 'voice_over', "
            "'sound_effect', 'music', 'transition')), "
            "content TEXT NOT NULL DEFAULT '', "
            "content_status TEXT NOT NULL DEFAULT 'draft' "
            "CHECK(content_status IN ('draft', 'confirmed', 'suggestion')), "
            "created_at TEXT NOT NULL, updated_at TEXT NOT NULL)"))
        || !execute(QStringLiteral(
            "CREATE INDEX script_blocks_episode_position "
            "ON script_blocks(episode_id, position, block_id)"))
        || !execute(QStringLiteral(
            "CREATE TABLE shots ("
            "shot_id TEXT PRIMARY KEY, "
            "episode_id TEXT NOT NULL REFERENCES episodes(episode_id) ON DELETE CASCADE, "
            "scene_id TEXT NOT NULL REFERENCES scenes(scene_id) ON DELETE CASCADE, "
            "position INTEGER NOT NULL CHECK(position >= 0), "
            "title TEXT NOT NULL, description TEXT NOT NULL DEFAULT '', "
            "content_status TEXT NOT NULL CHECK(content_status IN "
            "('draft', 'confirmed', 'suggestion')))"))
        || !execute(QStringLiteral(
            "CREATE INDEX shots_episode_position ON shots(episode_id, position, shot_id)"))
        || !execute(QStringLiteral(
            "CREATE TABLE shot_script_blocks ("
            "shot_id TEXT NOT NULL REFERENCES shots(shot_id) ON DELETE CASCADE, "
            "block_id TEXT NOT NULL REFERENCES script_blocks(block_id) ON DELETE CASCADE, "
            "PRIMARY KEY(shot_id, block_id))"))
        || !execute(QStringLiteral(
            "CREATE TABLE shot_bible_items ("
            "shot_id TEXT NOT NULL REFERENCES shots(shot_id) ON DELETE CASCADE, "
            "item_id TEXT NOT NULL REFERENCES bible_items(item_id) ON DELETE CASCADE, "
            "PRIMARY KEY(shot_id, item_id))"))
        || !execute(QStringLiteral(
            "CREATE TABLE visual_references ("
            "reference_id TEXT PRIMARY KEY, "
            "episode_id TEXT NOT NULL REFERENCES episodes(episode_id) ON DELETE CASCADE, "
            "title TEXT NOT NULL, description TEXT NOT NULL DEFAULT '', "
            "usage TEXT NOT NULL, "
            "scene_id TEXT NOT NULL REFERENCES scenes(scene_id) ON DELETE CASCADE, "
            "created_at TEXT NOT NULL, updated_at TEXT NOT NULL)"))
        || !execute(QStringLiteral(
            "CREATE TABLE visual_reference_shots ("
            "reference_id TEXT NOT NULL REFERENCES visual_references(reference_id) "
            "ON DELETE CASCADE, "
            "shot_id TEXT NOT NULL REFERENCES shots(shot_id) ON DELETE CASCADE, "
            "PRIMARY KEY(reference_id, shot_id))"))
        || !execute(QStringLiteral(
            "CREATE TABLE visual_reference_bible_items ("
            "reference_id TEXT NOT NULL REFERENCES visual_references(reference_id) "
            "ON DELETE CASCADE, "
            "item_id TEXT NOT NULL REFERENCES bible_items(item_id) ON DELETE CASCADE, "
            "PRIMARY KEY(reference_id, item_id))"))
        || !execute(QStringLiteral(
            "CREATE TABLE script_versions ("
            "version_id TEXT PRIMARY KEY, "
            "episode_id TEXT NOT NULL REFERENCES episodes(episode_id) ON DELETE CASCADE, "
            "language TEXT NOT NULL, "
            "version_type TEXT NOT NULL CHECK(version_type IN "
            "('original', 'translation', 'generated_candidate', 'user_edit', "
            "'confirmed', 'archived')), "
            "content_status TEXT NOT NULL CHECK(content_status IN "
            "('draft', 'confirmed', 'archived', 'candidate')), "
            "source_version_id TEXT REFERENCES script_versions(version_id) ON DELETE SET NULL, "
            "script_blocks_json TEXT NOT NULL, "
            "created_at TEXT NOT NULL, updated_at TEXT NOT NULL)"))
        || !execute(QStringLiteral(
            "CREATE INDEX script_versions_episode_created "
            "ON script_versions(episode_id, created_at, version_id)"))
        || !execute(QStringLiteral(
            "CREATE TABLE bible_items ("
            "item_id TEXT PRIMARY KEY, "
            "item_type TEXT NOT NULL CHECK(item_type IN "
            "('project_position', 'story_rule', 'era', 'character', 'location', "
            "'relationship', 'prop', 'visual_tone', 'continuity_fact', 'localization_term')), "
            "name TEXT NOT NULL, description TEXT NOT NULL DEFAULT '', "
            "content_status TEXT NOT NULL DEFAULT 'draft' "
            "CHECK(content_status IN ('draft', 'confirmed')), "
            "certainty_status TEXT NOT NULL DEFAULT 'provisional' "
            "CHECK(certainty_status IN ('confirmed', 'provisional', 'undecided', 'immutable')), "
            "details_json TEXT NOT NULL DEFAULT '{}', "
            "references_json TEXT NOT NULL DEFAULT '[]', "
            "created_at TEXT NOT NULL, updated_at TEXT NOT NULL)"))
        || !execute(QStringLiteral(
            "CREATE UNIQUE INDEX bible_items_type_name ON bible_items("
            "item_type, name COLLATE NOCASE, "
            "CASE WHEN item_type='localization_term' THEN lower(trim(CAST(COALESCE(json_extract(details_json,'$.sourceLanguage'),'') AS TEXT))) ELSE '' END, "
            "CASE WHEN item_type='localization_term' THEN lower(trim(CAST(COALESCE(json_extract(details_json,'$.targetLanguage'),'') AS TEXT))) ELSE '' END)"))
        || !execute(QStringLiteral(
            "CREATE TABLE episode_bible_items ("
            "episode_id TEXT NOT NULL REFERENCES episodes(episode_id) ON DELETE CASCADE, "
            "item_id TEXT NOT NULL REFERENCES bible_items(item_id) ON DELETE CASCADE, "
            "created_at TEXT NOT NULL, PRIMARY KEY(episode_id, item_id))"))
        || !execute(QStringLiteral(
            "CREATE TABLE content_history ("
            "revision_id TEXT PRIMARY KEY, scope_type TEXT NOT NULL, scope_id TEXT NOT NULL, "
            "created_at TEXT NOT NULL, summary TEXT NOT NULL, snapshot_json TEXT NOT NULL)"))
        || !createQualityReviewTable(database, errorMessage)
        || !execute(QStringLiteral(
            "CREATE TABLE story_impact_findings ("
            "impact_id TEXT PRIMARY KEY, "
            "source_item_id TEXT NOT NULL, source_item_name TEXT NOT NULL, "
            "change_summary TEXT NOT NULL, "
            "target_type TEXT NOT NULL CHECK(target_type IN "
            "('script_block', 'episode', 'unassessed', 'unsupported_asset', 'shot', "
            "'visual_reference', 'scene')), "
            "episode_id TEXT NOT NULL DEFAULT '', episode_title TEXT NOT NULL DEFAULT '', "
            "scene_id TEXT NOT NULL DEFAULT '', scene_title TEXT NOT NULL DEFAULT '', "
            "script_block_id TEXT NOT NULL DEFAULT '', block_type TEXT NOT NULL DEFAULT '', "
            "shot_id TEXT NOT NULL DEFAULT '', shot_title TEXT NOT NULL DEFAULT '', "
            "visual_reference_id TEXT NOT NULL DEFAULT '', "
            "visual_reference_title TEXT NOT NULL DEFAULT '', "
            "evidence TEXT NOT NULL DEFAULT '', "
            "assessment_status TEXT NOT NULL CHECK(assessment_status IN "
            "('located', 'unassessed')), "
            "review_status TEXT NOT NULL CHECK(review_status IN "
            "('open', 'reviewed', 'intentional')), "
            "reason TEXT NOT NULL DEFAULT '', created_at TEXT NOT NULL, updated_at TEXT NOT NULL)"))
        || !execute(QStringLiteral(
            "CREATE INDEX story_impact_source_created "
            "ON story_impact_findings(source_item_id, created_at)"))
        || !execute(QStringLiteral(
            "CREATE TABLE ai_generation_tasks ("
            "task_id TEXT PRIMARY KEY, operation TEXT NOT NULL, "
            "target_type TEXT NOT NULL, target_id TEXT NOT NULL DEFAULT '', "
            "target_title TEXT NOT NULL DEFAULT '', service_id TEXT NOT NULL, "
            "service_name TEXT NOT NULL, endpoint TEXT NOT NULL, model TEXT NOT NULL, "
            "status TEXT NOT NULL, context_manifest_json TEXT NOT NULL DEFAULT '{}', "
            "system_instruction TEXT NOT NULL DEFAULT '', request_text TEXT NOT NULL, "
            "candidate_text TEXT NOT NULL DEFAULT '', error_category TEXT NOT NULL DEFAULT '', "
            "error_message TEXT NOT NULL DEFAULT '', usage_json TEXT NOT NULL DEFAULT '{}', "
            "created_at TEXT NOT NULL, updated_at TEXT NOT NULL)"))
        || !execute(QStringLiteral(
            "CREATE INDEX ai_generation_tasks_updated "
            "ON ai_generation_tasks(updated_at DESC, task_id)"))) {
        rollback();
        return false;
    }
    const QString firstEpisodeId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString initialTitle = project.projectType == QStringLiteral("series")
                                     ? QStringLiteral("第 1 集")
                                     : QStringLiteral("短片");
    const QString createdAt = project.lastSavedAt.toString(Qt::ISODateWithMs);
    ScriptBlockDraft initialBlock;
    initialBlock.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    initialBlock.sortOrder = 0;
    {
        QSqlQuery insertEpisode(database);
        insertEpisode.prepare(QStringLiteral(
            "INSERT INTO episodes(episode_id, title, position, content_status, created_at, "
            "updated_at) VALUES(?, ?, 0, 'draft', ?, ?)"));
        insertEpisode.addBindValue(firstEpisodeId);
        insertEpisode.addBindValue(initialTitle);
        insertEpisode.addBindValue(createdAt);
        insertEpisode.addBindValue(createdAt);
        QSqlQuery insertEpisodeBrief(database);
        insertEpisodeBrief.prepare(QStringLiteral(
            "INSERT INTO episode_brief(episode_id) VALUES(?)"));
        insertEpisodeBrief.addBindValue(firstEpisodeId);
        QSqlQuery insertEpisodeScript(database);
        insertEpisodeScript.prepare(QStringLiteral(
            "INSERT INTO episode_script_draft(episode_id, content) VALUES(?, '')"));
        insertEpisodeScript.addBindValue(firstEpisodeId);
        QSqlQuery insertScriptBlock(database);
        insertScriptBlock.prepare(QStringLiteral(
            "INSERT INTO script_blocks(block_id, episode_id, scene_id, position, block_type, "
            "content, content_status, created_at, updated_at) "
            "VALUES(?, ?, NULL, 0, 'unstructured_text', '', 'draft', ?, ?)"));
        insertScriptBlock.addBindValue(initialBlock.id);
        insertScriptBlock.addBindValue(firstEpisodeId);
        insertScriptBlock.addBindValue(createdAt);
        insertScriptBlock.addBindValue(createdAt);
        if (!insertEpisode.exec() || !insertEpisodeBrief.exec() || !insertEpisodeScript.exec()) {
            assignError(errorMessage,
                        QStringLiteral("无法创建首个剧集内容单元。"));
            rollback();
            return false;
        }
        if (!insertScriptBlock.exec()) {
            assignError(errorMessage,
                        databaseFailure(QStringLiteral("无法创建剧本初始段落"),
                                        insertScriptBlock.lastError()));
            rollback();
            return false;
        }
    }
    EpisodeDraft firstEpisode;
    firstEpisode.id = firstEpisodeId;
    firstEpisode.title = initialTitle;
    firstEpisode.sortOrder = 0;
    firstEpisode.brief.language = QStringLiteral("中文");
    firstEpisode.scriptBlocks.append(initialBlock);
    ProjectDraft initialSnapshot;
    initialSnapshot.brief = draft.brief;
    initialSnapshot.episodes.append(firstEpisode);
    const auto insertInitialHistory = [&](const QString& scopeType,
                                          const QString& scopeId,
                                          const QString& summary,
                                          const QJsonObject& snapshot) {
        QSqlQuery query(database);
        query.prepare(QStringLiteral(
            "INSERT INTO content_history(revision_id, scope_type, scope_id, created_at, "
            "summary, snapshot_json) VALUES(?, ?, ?, ?, ?, ?)"));
        query.addBindValue(QUuid::createUuid().toString(QUuid::WithoutBraces));
        query.addBindValue(scopeType);
        query.addBindValue(scopeId);
        query.addBindValue(createdAt);
        query.addBindValue(summary);
        query.addBindValue(jsonText(snapshot));
        return query.exec();
    };
    if (!insertInitialHistory(QStringLiteral("project"), project.id,
                              QStringLiteral("作品已创建"), projectSnapshot(initialSnapshot))
        || !insertInitialHistory(QStringLiteral("episode"), firstEpisodeId,
                                 QStringLiteral("内容单元已创建"),
                                 episodeSnapshot(firstEpisode))) {
        assignError(errorMessage,
                    QStringLiteral("无法创建初始修改历史，作品数据库未完成初始化。"));
        rollback();
        return false;
    }
    if (!documents::createImportTable(database, errorMessage)
        || !execute(QStringLiteral("ALTER TABLE shots ADD COLUMN design_json TEXT NOT NULL DEFAULT '{}'"))
        || !execute(QStringLiteral("ALTER TABLE scenes ADD COLUMN breakdown_json TEXT NOT NULL DEFAULT '{}'"))
        || !createSceneReferenceTable(database, errorMessage)
        || !execute(QStringLiteral("ALTER TABLE visual_references ADD COLUMN assets_json TEXT NOT NULL DEFAULT '[]'"))
        || !execute(shotWorkflowMigration())
        || !execute(shotDesignCandidatesMigration())
        || !execute(createMediaAssetsTable())
        || !execute(createShotMediaAssetsTable())
        || !execute(QStringLiteral("CREATE INDEX media_assets_type ON media_assets(media_type, asset_id)"))
        || !execute(QStringLiteral("CREATE INDEX shot_media_assets_asset ON shot_media_assets(asset_id, shot_id)"))
        || !createVoiceProfileTable(database, errorMessage)
        || !createDialogueLineTable(database, errorMessage)
        || !createSoundCueTable(database, errorMessage)
        || !createSubtitleTrackTable(database, errorMessage)
        || !createEditSequenceTable(database, errorMessage)
        || !createSequenceHistoryTable(database, errorMessage)
        || !createVoiceAuthorizationTable(database, errorMessage)
        || !createSequenceReviewRunTable(database, errorMessage)
        || !execute(QStringLiteral("PRAGMA user_version=67"))) {
        rollback();
        return false;
    }
    if (!database.commit()) {
        assignError(errorMessage,
                    databaseFailure(QStringLiteral("无法提交作品数据库初始化"),
                                    database.lastError()));
        rollback();
        return false;
    }
        return true;
}

bool ProjectRepository::readProjectInfo(QSqlDatabase& database,
                                        const QString& projectPath,
                                        ProjectInfo* project,
                                        QString* errorMessage) const
{
    {
        QSqlQuery integrity(database);
        if (!integrity.exec(QStringLiteral("PRAGMA integrity_check"))
            || !integrity.next()
            || integrity.value(0).toString() != QStringLiteral("ok")) {
            assignError(errorMessage, QStringLiteral("作品数据库校验失败，原文件已保留。"));
            return false;
        }
    }

    QVariant schemaVersion;
    if (!readScalar(database, QStringLiteral("PRAGMA user_version"),
                    &schemaVersion, errorMessage)) {
        return false;
    }
    if (schemaVersion.toInt() < 1 || schemaVersion.toInt() > 67) {
        assignError(errorMessage, QStringLiteral("作品数据库版本不受当前应用支持。"));
        return false;
    }

    QSqlQuery query(database);
    const QString statement = schemaVersion.toInt() == 1
                                  ? QStringLiteral(
                                        "SELECT project_id, name, created_at, created_at, "
                                        "'single_short', 'draft' "
                                        "FROM project_info WHERE singleton=1")
                                  : schemaVersion.toInt() == 2
                                        ? QStringLiteral(
                                              "SELECT project_id, name, created_at, updated_at, "
                                              "project_type, 'draft' "
                                              "FROM project_info WHERE singleton=1")
                                        : QStringLiteral(
                                              "SELECT project_id, name, created_at, updated_at, "
                                              "project_type, content_status "
                                              "FROM project_info WHERE singleton=1");
    const QString metadataStatement = schemaVersion.toInt() >= 10
        ? QStringLiteral("SELECT project_id, name, created_at, updated_at, "
                         "project_type, content_status, archived "
                         "FROM project_info WHERE singleton=1") : statement;
    if (!query.exec(metadataStatement)
        || !query.next()) {
        assignError(errorMessage, QStringLiteral("作品数据库缺少有效的作品信息。"));
        return false;
    }

    ProjectInfo loaded;
    loaded.id = query.value(0).toString();
    loaded.name = query.value(1).toString();
    loaded.path = projectPath;
    loaded.projectType = query.value(4).toString();
    loaded.contentStatus = query.value(5).toString();
    loaded.archived = schemaVersion.toInt() >= 10 && query.value(6).toBool();
    loaded.lastSavedAt = QDateTime::fromString(query.value(3).toString(), Qt::ISODateWithMs);
    if (QUuid::fromString(loaded.id).isNull() || loaded.name.trimmed().isEmpty()
        || (loaded.projectType != QStringLiteral("single_short")
            && loaded.projectType != QStringLiteral("series"))
        || (loaded.contentStatus != QStringLiteral("draft")
            && loaded.contentStatus != QStringLiteral("confirmed"))) {
        assignError(errorMessage, QStringLiteral("作品身份、名称、类型或确认状态无效，数据库已保留。"));
        return false;
    }
    *project = loaded;
    return true;
}

bool ProjectRepository::isDirectChildOfLibrary(const QString& projectPath) const
{
    if (m_libraryRoot.isEmpty()) {
        return false;
    }
    const QString canonicalRoot = QFileInfo(m_libraryRoot).canonicalFilePath();
    const QString canonicalProject = QFileInfo(projectPath).canonicalFilePath();
    if (canonicalRoot.isEmpty() || canonicalProject.isEmpty()) {
        return false;
    }

    const QString relativePath = QDir(canonicalRoot).relativeFilePath(canonicalProject);
    return relativePath != QStringLiteral(".")
           && relativePath != QStringLiteral("..")
           && !relativePath.startsWith(QStringLiteral("../"))
           && !relativePath.contains(QLatin1Char('/'));
}

void ProjectRepository::releaseDatabase()
{
    if (m_connectionName.isEmpty()) {
        return;
    }
    closeConnection(&m_database, m_connectionName);
    m_connectionName.clear();
}

} // 命名空间 sceneforge::project
