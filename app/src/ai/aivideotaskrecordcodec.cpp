#include "aivideotaskrecordcodec.h"

#include <QDateTime>
#include <QJsonDocument>
#include <QJsonValue>
#include <QSet>
#include <QUuid>

#include <cmath>

namespace sceneforge::ai {
namespace {

bool isUuid(const QString& value)
{
    return !value.isEmpty() && !QUuid::fromString(value).isNull();
}

bool containsOnlyHex(const QString& value)
{
    for (const QChar character : value) {
        if (!((character >= QLatin1Char('0') && character <= QLatin1Char('9'))
              || (character >= QLatin1Char('a') && character <= QLatin1Char('f')))) {
            return false;
        }
    }
    return true;
}

bool validPartialReference(const QJsonObject& metadata)
{
    const QJsonValue value = metadata.value(QStringLiteral("partialReference"));
    if (value.isUndefined()) return true;
    if (!value.isObject()) return false;
    const QJsonObject partial = value.toObject();
    const QJsonArray aspects = partial.value(QStringLiteral("aspectKeys")).toArray();
    static const QSet<QString> allowed{
        QStringLiteral("character"), QStringLiteral("costume"), QStringLiteral("action"),
        QStringLiteral("expression"), QStringLiteral("composition"), QStringLiteral("camera"),
        QStringLiteral("environment"), QStringLiteral("lighting"), QStringLiteral("color"),
        QStringLiteral("style")};
    QSet<QString> seen;
    for (const QJsonValue& aspectValue : aspects) {
        const QString aspect = aspectValue.toString();
        if (!aspectValue.isString() || !allowed.contains(aspect) || seen.contains(aspect)) {
            return false;
        }
        seen.insert(aspect);
    }
    return partial.value(QStringLiteral("schemaVersion")).toInt() == 1
        && aspects.size() > 0 && aspects.size() <= allowed.size()
        && partial.value(QStringLiteral("guidance")).isString()
        && partial.value(QStringLiteral("guidance")).toString().size() <= 1000;
}

bool validContinuityReview(const QJsonObject& metadata)
{
    const QJsonValue value = metadata.value(QStringLiteral("continuityReview"));
    if (value.isUndefined()) return true;
    if (!value.isObject()) return false;
    const QJsonObject review = value.toObject();
    const QString reason = review.value(QStringLiteral("reason")).toString();
    return review.value(QStringLiteral("schemaVersion")).toInt() == 1
        && review.value(QStringLiteral("status")).toString()
            == QStringLiteral("intentional_change")
        && !reason.trimmed().isEmpty() && reason.size() <= 2000
        && QDateTime::fromString(review.value(QStringLiteral("reviewedAt")).toString(),
                                 Qt::ISODateWithMs).isValid();
}

void assignError(QString* destination, const QString& message)
{
    if (destination) *destination = message;
}

} // namespace

QJsonObject AiVideoTaskRecordCodec::encodeTaskMetadata(const AiVideoTaskMetadata& metadata)
{
    QJsonArray childIds;
    for (const QString& id : metadata.childTaskIds) childIds.append(id);
    return {
        {QStringLiteral("schemaVersion"), metadata.schemaVersion},
        {QStringLiteral("kind"), metadata.kind},
        {QStringLiteral("batchId"), metadata.batchId},
        {QStringLiteral("parentTaskId"), metadata.parentTaskId},
        {QStringLiteral("targetShotId"), metadata.targetShotId},
        {QStringLiteral("childTaskIds"), childIds}
    };
}

bool AiVideoTaskRecordCodec::decodeTaskMetadata(const QJsonObject& value,
                                                const QString& targetType,
                                                const QString& targetId,
                                                AiVideoTaskMetadata* metadata,
                                                QString* errorMessage)
{
    if (!metadata) {
        assignError(errorMessage, QStringLiteral("视频任务元数据输出参数无效。"));
        return false;
    }
    AiVideoTaskMetadata decoded;
    decoded.schemaVersion = value.value(QStringLiteral("schemaVersion")).toInt();
    decoded.kind = value.value(QStringLiteral("kind")).toString();
    decoded.batchId = value.value(QStringLiteral("batchId")).toString();
    decoded.parentTaskId = value.value(QStringLiteral("parentTaskId")).toString();
    decoded.targetShotId = value.value(QStringLiteral("targetShotId")).toString();
    const QJsonValue childrenValue = value.value(QStringLiteral("childTaskIds"));
    if (!childrenValue.isArray()) {
        assignError(errorMessage, QStringLiteral("视频任务子项清单格式无效。"));
        return false;
    }
    QSet<QString> childIds;
    for (const QJsonValue& child : childrenValue.toArray()) {
        if (!child.isString() || !isUuid(child.toString()) || childIds.contains(child.toString())) {
            assignError(errorMessage, QStringLiteral("视频任务包含重复或无效的子任务身份。"));
            return false;
        }
        childIds.insert(child.toString());
        decoded.childTaskIds.append(child.toString());
    }

    const bool single = decoded.kind == QStringLiteral("single")
                        && targetType == QStringLiteral("shot")
                        && decoded.targetShotId == targetId
                        && decoded.parentTaskId.isEmpty() && decoded.childTaskIds.isEmpty();
    const bool batch = decoded.kind == QStringLiteral("batch")
                       && targetType == QStringLiteral("episode")
                       && decoded.targetShotId.isEmpty() && decoded.parentTaskId.isEmpty()
                       && !decoded.childTaskIds.isEmpty();
    const bool child = decoded.kind == QStringLiteral("shot")
                       && targetType == QStringLiteral("shot")
                       && decoded.targetShotId == targetId
                       && isUuid(decoded.parentTaskId) && decoded.childTaskIds.isEmpty();
    if (decoded.schemaVersion != 1 || !isUuid(decoded.batchId)
        || !(single || batch || child)) {
        assignError(errorMessage, QStringLiteral("视频任务类型与稳定作品身份不一致。"));
        return false;
    }
    *metadata = decoded;
    if (errorMessage) errorMessage->clear();
    return true;
}

QJsonArray AiVideoTaskRecordCodec::encodeCandidates(
    const QList<AiVideoCandidateRecord>& candidates)
{
    QJsonArray result;
    for (const AiVideoCandidateRecord& candidate : candidates) {
        result.append(QJsonObject{
            {QStringLiteral("id"), candidate.id},
            {QStringLiteral("mediaAssetId"), candidate.mediaAssetId},
            {QStringLiteral("providerCandidateId"), candidate.providerCandidateId},
            {QStringLiteral("format"), candidate.format},
            {QStringLiteral("durationMilliseconds"),
             static_cast<double>(candidate.durationMilliseconds)},
            {QStringLiteral("audioStatus"), candidate.audioStatus},
            {QStringLiteral("reviewStatus"), candidate.reviewStatus},
            {QStringLiteral("rightsStatus"), candidate.rightsStatus},
            {QStringLiteral("generatedAt"), candidate.generatedAt},
            {QStringLiteral("contextFingerprint"), candidate.contextFingerprint},
            {QStringLiteral("metadata"), candidate.metadata}
        });
    }
    return result;
}

bool AiVideoTaskRecordCodec::decodeCandidates(const QJsonArray& value,
                                              QList<AiVideoCandidateRecord>* candidates,
                                              QString* errorMessage)
{
    if (!candidates || value.size() > 32) {
        assignError(errorMessage, QStringLiteral("视频候选数量无效。"));
        return false;
    }
    QList<AiVideoCandidateRecord> decoded;
    QSet<QString> candidateIds;
    QSet<QString> assetIds;
    static const QSet<QString> formats{
        QStringLiteral("mp4"), QStringLiteral("mov"), QStringLiteral("m4v")};
    static const QSet<QString> audioStatuses{
        QStringLiteral("unknown"), QStringLiteral("has_audio"), QStringLiteral("silent")};
    static const QSet<QString> reviewStatuses{
        QStringLiteral("pending_review"), QStringLiteral("alternate"),
        QStringLiteral("accepted"), QStringLiteral("rejected")};
    static const QSet<QString> rightsStatuses{
        QStringLiteral("unknown"), QStringLiteral("pending"), QStringLiteral("authorized"),
        QStringLiteral("restricted"), QStringLiteral("unusable")};

    for (const QJsonValue& item : value) {
        if (!item.isObject()) {
            assignError(errorMessage, QStringLiteral("视频候选记录必须是对象。"));
            return false;
        }
        const QJsonObject object = item.toObject();
        AiVideoCandidateRecord candidate;
        candidate.id = object.value(QStringLiteral("id")).toString();
        candidate.mediaAssetId = object.value(QStringLiteral("mediaAssetId")).toString();
        candidate.providerCandidateId = object.value(QStringLiteral("providerCandidateId")).toString();
        candidate.format = object.value(QStringLiteral("format")).toString();
        const double duration = object.value(QStringLiteral("durationMilliseconds")).toDouble(-1);
        if (!std::isfinite(duration) || duration < 0 || duration > 3600000
            || std::floor(duration) != duration) {
            assignError(errorMessage, QStringLiteral("视频候选时长无效，记录未保存。"));
            return false;
        }
        candidate.durationMilliseconds = static_cast<qint64>(duration);
        candidate.audioStatus = object.value(QStringLiteral("audioStatus")).toString();
        candidate.reviewStatus = object.value(QStringLiteral("reviewStatus")).toString();
        candidate.rightsStatus = object.value(QStringLiteral("rightsStatus")).toString();
        candidate.generatedAt = object.value(QStringLiteral("generatedAt")).toString();
        candidate.contextFingerprint = object.value(QStringLiteral("contextFingerprint")).toString();
        candidate.metadata = object.value(QStringLiteral("metadata")).toObject();
        const QDateTime generatedAt = QDateTime::fromString(candidate.generatedAt, Qt::ISODateWithMs);
        if (!isUuid(candidate.id) || !isUuid(candidate.mediaAssetId)
            || candidateIds.contains(candidate.id) || assetIds.contains(candidate.mediaAssetId)
            || candidate.providerCandidateId.size() > 256
            || !formats.contains(candidate.format)
            || duration != static_cast<double>(candidate.durationMilliseconds)
            || !audioStatuses.contains(candidate.audioStatus)
            || !reviewStatuses.contains(candidate.reviewStatus)
            || !rightsStatuses.contains(candidate.rightsStatus) || !generatedAt.isValid()
            || candidate.contextFingerprint.size() != 64
            || !containsOnlyHex(candidate.contextFingerprint)
            || candidate.metadata.size() > 64
            || QJsonDocument(candidate.metadata).toJson().size() > 16384
            || !validPartialReference(candidate.metadata)
            || !validContinuityReview(candidate.metadata)) {
            assignError(errorMessage, QStringLiteral("视频候选元数据无效，记录未保存。"));
            return false;
        }
        candidateIds.insert(candidate.id);
        assetIds.insert(candidate.mediaAssetId);
        decoded.append(candidate);
    }
    *candidates = decoded;
    if (errorMessage) errorMessage->clear();
    return true;
}

} // namespace sceneforge::ai
