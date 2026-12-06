#pragma once

#include "aiserviceprofile.h"

#include <QByteArray>
#include <QList>
#include <QStringList>
#include <QVariantMap>

namespace sceneforge::ai {

// 引用通过作品内稳定身份选择；内容仅在发送前经受控读取后填充，不保存到任务快照。
struct AiVideoReference {
    QString assetId;
    QString role;
    QString mediaType;
    QString format;
    QByteArray content;
};

// 一次视频生成请求使用的稳定作品身份和用户确认后的生成要求。
struct AiVideoGenerationRequest {
    QString batchId;
    QString projectId;
    QString episodeId;
    QString sceneId;
    QString shotId;
    QString visualType;
    QString prompt;
    QString continuityIntent = QStringLiteral("maintain");
    QString continuityChangeNote;
    QString negativePrompt;
    QString preserveElements;
    QString avoidElements;
    QString preferredReferenceElements;
    QString subject;
    QString action;
    QString expression;
    QString environment;
    QString framing;
    QString cameraAngle;
    QString cameraMovement;
    QString emotion;
    QString pace;
    QString visualStyle;
    QString motionElements;
    QString stillElements;
    QVariantList dynamicComicFrames;
    QString aspectRatio;
    QString resolution;
    int desiredDurationSeconds = 0;
    int candidateCount = 1;
    QVariantMap contextManifest;
    QList<AiVideoReference> references;
};

// 未获服务方确认的限制保持为空或 0，调用方不得把未知值当作无限制或承诺。
struct AiVideoServiceCapabilities {
    QStringList visualTypes;
    QStringList aspectRatios;
    QStringList resolutions;
    int minimumDurationSeconds = 0;
    int maximumDurationSeconds = 0;
    int maximumCandidates = 0;
    int maximumImageReferences = 0;
    int maximumVideoReferences = 0;
    bool supportsVideoReferences = false;
    bool videoReferenceSupportKnown = false;
    bool supportsCancellation = false;
    bool canEstimateUsage = false;
    QString constraintsSource;
};

struct AiVideoPreflight {
    bool valid = false;
    QStringList constraints;
    QStringList blockers;
    QStringList warnings;
    QStringList adjustments;
    QStringList unknowns;
};

struct AiVideoJobSnapshot {
    QString normalizedStatus;
    double progress = -1.0;
    QString providerMessage;
};

struct AiVideoCandidatePayload {
    QString providerCandidateId;
    QString format;
    QString mimeType;
    QByteArray content;
    qint64 durationMilliseconds = 0;
    QString audioStatus = QStringLiteral("unknown");
    QVariantMap metadata;
};

AiVideoPreflight preflightAiVideoRequest(
    const AiServiceProfile& profile,
    const AiVideoGenerationRequest& request,
    const AiVideoServiceCapabilities& capabilities,
    const QList<AiVideoReference>& references = {});

// 服务协议边界。真实适配器须在阻塞工作线程中调用；网络任务标识仅在本地任务映射中保存。
class AiVideoServiceAdapter {
public:
    virtual ~AiVideoServiceAdapter() = default;

    virtual AiVideoServiceCapabilities capabilities(const AiServiceProfile& profile) const = 0;
    virtual bool submit(const AiServiceProfile& profile,
                        const QString& secret,
                        const AiVideoGenerationRequest& request,
                        QString* providerTaskId,
                        QString* errorMessage) = 0;
    virtual bool poll(const AiServiceProfile& profile,
                      const QString& secret,
                      const QString& providerTaskId,
                      AiVideoJobSnapshot* snapshot,
                      QString* errorMessage) = 0;
    virtual bool fetchCandidates(const AiServiceProfile& profile,
                                 const QString& secret,
                                 const QString& providerTaskId,
                                 QList<AiVideoCandidatePayload>* candidates,
                                 QString* errorMessage) = 0;
    virtual bool cancel(const AiServiceProfile& profile,
                        const QString& secret,
                        const QString& providerTaskId,
                        QString* errorMessage) = 0;
};

} // namespace sceneforge::ai
