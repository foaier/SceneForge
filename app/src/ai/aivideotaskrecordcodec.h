#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>

namespace sceneforge::ai {

// 视频任务在作品现有 AI 任务表中的结构化索引；服务密钥和凭据不属于任务快照。
struct AiVideoTaskMetadata {
    int schemaVersion = 1;
    QString kind;
    QString batchId;
    QString parentTaskId;
    QString targetShotId;
    QStringList childTaskIds;
};

// 候选只引用作品内生成媒体资产；状态与正式镜头媒体关联相互独立。
struct AiVideoCandidateRecord {
    QString id;
    QString mediaAssetId;
    QString providerCandidateId;
    QString format;
    qint64 durationMilliseconds = 0;
    QString audioStatus = QStringLiteral("unknown");
    QString reviewStatus = QStringLiteral("pending_review");
    QString rightsStatus = QStringLiteral("unknown");
    QString generatedAt;
    QString contextFingerprint;
    QJsonObject metadata;
};

class AiVideoTaskRecordCodec final {
public:
    static QJsonObject encodeTaskMetadata(const AiVideoTaskMetadata& metadata);
    static bool decodeTaskMetadata(const QJsonObject& value,
                                   const QString& targetType,
                                   const QString& targetId,
                                   AiVideoTaskMetadata* metadata,
                                   QString* errorMessage = nullptr);
    static QJsonArray encodeCandidates(const QList<AiVideoCandidateRecord>& candidates);
    static bool decodeCandidates(const QJsonArray& value,
                                 QList<AiVideoCandidateRecord>* candidates,
                                 QString* errorMessage = nullptr);
};

} // namespace sceneforge::ai
