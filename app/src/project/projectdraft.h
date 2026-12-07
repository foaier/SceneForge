#pragma once

#include "../documents/documentimport.h"
#include "shotdesign.h"
#include "shotdesigncandidate.h"
#include "scenebreakdown.h"
#include "voiceprofile.h"
#include "voiceauthorization.h"
#include "dialogueline.h"
#include "soundcue.h"
#include "subtitletrack.h"
#include "editsequence.h"

#include <QString>
#include <QList>
#include <QStringList>
#include <QVariantMap>

namespace sceneforge::project {

struct CreativeBrief {
    QString description = QStringLiteral("");
    QString storySynopsis = QStringLiteral("");
    QString genre = QStringLiteral("");
    QString theme = QStringLiteral("");
    QString centralConflict = QStringLiteral("");
    QString characterRelationships = QStringLiteral("");
    QString endingDirection = QStringLiteral("");
    QString episodeOutline = QStringLiteral("");
    QString sceneOutline = QStringLiteral("");
    QString targetAudience = QStringLiteral("");
    QString tone = QStringLiteral("");
    QString targetDuration = QStringLiteral("");
    QString language = QStringLiteral("中文");
    QString platformDirection = QStringLiteral("");
    QString requiredElements = QStringLiteral("");
    QString forbiddenElements = QStringLiteral("");
};

struct SceneDraft {
    QString id;
    int sortOrder = 0;
    QString title = QStringLiteral("");
    QString goal = QStringLiteral("");
    QString conflictOrTurn = QStringLiteral("");
    int targetDurationSeconds = 0;
    SceneBreakdown breakdown;
    QStringList bibleItemIds;
    QString contentStatus = QStringLiteral("draft");
};

struct ScriptBlockDraft {
    QString id;
    QString sceneId;
    QString blockType = QStringLiteral("unstructured_text");
    QString text = QStringLiteral("");
    QString contentStatus = QStringLiteral("draft");
    int sortOrder = 0;
};

// 作品内可复用的本地媒体文件；媒体能力尚未探测时只记录来源，不推断可播放性。
struct MediaAssetDraft {
    QString id;
    QString mediaType;
    QString sourceName;
    QString relativePath;
    QString format;
    QString sha256;
    qint64 fileSize = 0;
    QString sourceType = QStringLiteral("imported");
    QString rightsStatus = QStringLiteral("unknown");
    QString createdAt;
};

// 镜头与素材之间带用途的稳定关联；素材可被多个镜头复用。
struct ShotMediaLinkDraft {
    QString assetId;
    QString usage;
    int sortOrder = 0;
};

// 手工维护的镜头草稿；镜头与场次、剧本段落及设定通过稳定 ID 关联。
struct ShotDraft {
    QString id;
    QString sceneId;
    int sortOrder = 0;
    QString title = QStringLiteral("新建镜头");
    QString description = QStringLiteral("");
    ShotDesign design;
    QString contentStatus = QStringLiteral("draft");
    QString workflowStatus = QStringLiteral("to_design");
    QStringList scriptBlockIds;
    QStringList bibleItemIds;
    QList<ShotMediaLinkDraft> mediaAssets;
    QList<ShotDesignCandidateDraft> designCandidates;
};

// 视觉参考及实际图片候选；来源、授权和选择状态与关联关系一起保存。
struct VisualReferenceDraft {
    QString id;
    QString title = QStringLiteral("新建视觉参考");
    QString description = QStringLiteral("");
    QString usage = QStringLiteral("composition");
    QString sceneId;
    QStringList shotIds;
    QStringList bibleItemIds;
    QVariantList assets;
};

struct ScriptVersionDraft {
    QString id;
    QString language = QStringLiteral("中文");
    QString versionType = QStringLiteral("original");
    QString contentStatus = QStringLiteral("draft");
    QString sourceVersionId;
    QList<ScriptBlockDraft> blocks;
};

struct BibleItemDraft {
    QString id;
    QString itemType;
    QString name;
    QString description = QStringLiteral("");
    QString contentStatus = QStringLiteral("draft");
    QString certaintyStatus = QStringLiteral("provisional");
    QVariantMap details;
    struct Reference {
        QString source;
        QString purpose;
    };
    QList<Reference> references;
};

struct StoryImpactDraft {
    QString id = QStringLiteral("");
    QString sourceItemId = QStringLiteral("");
    QString sourceItemName = QStringLiteral("");
    QString changeSummary = QStringLiteral("");
    QString targetType = QStringLiteral("");
    QString episodeId = QStringLiteral("");
    QString episodeTitle = QStringLiteral("");
    QString sceneId = QStringLiteral("");
    QString sceneTitle = QStringLiteral("");
    QString scriptBlockId = QStringLiteral("");
    QString blockType = QStringLiteral("");
    QString shotId = QStringLiteral("");
    QString shotTitle = QStringLiteral("");
    QString visualReferenceId = QStringLiteral("");
    QString visualReferenceTitle = QStringLiteral("");
    QString evidence = QStringLiteral("");
    QString assessmentStatus = QStringLiteral("unassessed");
    QString reviewStatus = QStringLiteral("open");
    QString reason = QStringLiteral("");
    QString createdAt = QStringLiteral("");
};

// 作品内的 AI 任务记录；请求正文和候选只保存在用户当前作品中，不含服务密钥。
struct AiGenerationTaskDraft {
    QString id = QStringLiteral("");
    QString operation = QStringLiteral("");
    QString targetType = QStringLiteral("");
    QString targetId = QStringLiteral("");
    QString targetTitle = QStringLiteral("");
    QString serviceId = QStringLiteral("");
    QString serviceName = QStringLiteral("");
    QString endpoint = QStringLiteral("");
    QString model = QStringLiteral("");
    QString status = QStringLiteral("awaiting_confirmation");
    QString contextManifestJson = QStringLiteral("{}");
    QString systemInstruction = QStringLiteral("");
    QString requestText = QStringLiteral("");
    QString candidateText = QStringLiteral("");
    QString errorCategory = QStringLiteral("");
    QString errorMessage = QStringLiteral("");
    QVariantMap usage;
    QString createdAt = QStringLiteral("");
    QString updatedAt = QStringLiteral("");
};

struct EpisodeDraft {
    QString id;
    QString title;
    int sortOrder = 0;
    QString contentStatus = QStringLiteral("draft");
    CreativeBrief brief;
    QString scriptText = QStringLiteral("");
    QList<SceneDraft> scenes;
    QList<ScriptBlockDraft> scriptBlocks;
    QList<ShotDraft> shots;
    QList<VisualReferenceDraft> visualReferences;
    QList<ScriptVersionDraft> scriptVersions;
    QStringList bibleItemIds;
};

struct ProjectDraft {
    QString contentStatus = QStringLiteral("draft");
    CreativeBrief brief;
    QList<BibleItemDraft> bibleItems;
    QList<VoiceProfileDraft> voiceProfiles;
    QList<DialogueLineDraft> dialogueLines;
    QList<SoundCueDraft> soundCues;
    QList<SubtitleTrackDraft> subtitleTracks;
    QList<EditSequenceDraft> editSequences;
    QList<VoiceAuthorizationDraft> voiceAuthorizations;
    QList<EpisodeDraft> episodes;
    QList<AiGenerationTaskDraft> aiGenerationTasks;
    QList<documents::ImportRecord> documentImports;
    QList<MediaAssetDraft> mediaAssets;
};

} // 命名空间 sceneforge::project
