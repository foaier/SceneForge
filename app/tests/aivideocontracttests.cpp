#include "../src/ai/aivideogenerationcontract.h"
#include "../src/ai/aivideotaskrecordcodec.h"

#include <QCoreApplication>
#include <QUuid>

#include <iostream>
#include <stdexcept>

using namespace sceneforge::ai;

namespace {

void require(bool condition, const QString& message)
{
    if (!condition) {
        throw std::runtime_error(message.toStdString());
    }
}

QString newId()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

AiServiceProfile videoProfile()
{
    AiServiceProfile profile;
    profile.id = newId();
    profile.name = QStringLiteral("模拟视频服务");
    profile.capability = QStringLiteral("video");
    profile.protocol = QStringLiteral("video_unverified");
    profile.endpoint = QStringLiteral("https://video.example/v1");
    profile.model = QStringLiteral("video-model");
    profile.dataHandlingNote = QStringLiteral("模拟服务；条款未核验。");
    return profile;
}

AiVideoGenerationRequest request()
{
    AiVideoGenerationRequest value;
    value.projectId = newId();
    value.episodeId = newId();
    value.sceneId = newId();
    value.shotId = newId();
    value.visualType = QStringLiteral("live_action");
    value.prompt = QStringLiteral("雨夜中，角色转身望向门口。");
    value.aspectRatio = QStringLiteral("9:16");
    value.resolution = QStringLiteral("720p");
    value.desiredDurationSeconds = 8;
    value.candidateCount = 1;
    value.contextManifest.insert(QStringLiteral("sources"), QStringList{value.shotId});
    return value;
}

class SimulatedVideoAdapter final : public AiVideoServiceAdapter {
public:
    AiVideoServiceCapabilities capabilities(const AiServiceProfile&) const override
    {
        AiVideoServiceCapabilities value;
        value.visualTypes = {QStringLiteral("live_action")};
        value.aspectRatios = {QStringLiteral("9:16")};
        value.resolutions = {QStringLiteral("720p")};
        value.minimumDurationSeconds = 4;
        value.maximumDurationSeconds = 10;
        value.maximumCandidates = 2;
        value.maximumImageReferences = 1;
        value.supportsCancellation = true;
        value.canEstimateUsage = true;
        value.constraintsSource = QStringLiteral("模拟契约 fixture");
        return value;
    }

    bool submit(const AiServiceProfile&,
                const QString& secret,
                const AiVideoGenerationRequest&,
                QString* providerTaskId,
                QString* errorMessage) override
    {
        if (secret.isEmpty() || providerTaskId == nullptr) {
            if (errorMessage) *errorMessage = QStringLiteral("模拟提交参数无效。");
            return false;
        }
        *providerTaskId = QStringLiteral("fixture-job-17");
        m_cancelled = false;
        return true;
    }

    bool poll(const AiServiceProfile&,
              const QString& secret,
              const QString& providerTaskId,
              AiVideoJobSnapshot* snapshot,
              QString*) override
    {
        if (providerTaskId != QStringLiteral("fixture-job-17") || secret.isEmpty()
            || snapshot == nullptr) return false;
        snapshot->normalizedStatus = m_cancelled ? QStringLiteral("cancelled")
                                                  : QStringLiteral("succeeded");
        snapshot->progress = m_cancelled ? -1.0 : 1.0;
        return true;
    }

    bool fetchCandidates(const AiServiceProfile&,
                         const QString& secret,
                         const QString& providerTaskId,
                         QList<AiVideoCandidatePayload>* candidates,
                         QString*) override
    {
        if (secret.isEmpty() || providerTaskId != QStringLiteral("fixture-job-17")
            || candidates == nullptr || m_cancelled) return false;
        AiVideoCandidatePayload candidate;
        candidate.providerCandidateId = QStringLiteral("fixture-candidate-1");
        candidate.format = QStringLiteral("mp4");
        candidate.mimeType = QStringLiteral("video/mp4");
        candidate.content = QByteArray(4, '\0') + QByteArrayLiteral("ftypisomfixture");
        candidate.durationMilliseconds = 8000;
        candidate.audioStatus = QStringLiteral("unknown");
        candidates->append(candidate);
        return true;
    }

    bool cancel(const AiServiceProfile&,
                const QString& secret,
                const QString& providerTaskId,
                QString*) override
    {
        if (secret.isEmpty() || providerTaskId != QStringLiteral("fixture-job-17")) return false;
        m_cancelled = true;
        return true;
    }

private:
    bool m_cancelled = false;
};

void verifyPreflight()
{
    const AiServiceProfile profile = videoProfile();
    AiVideoGenerationRequest value = request();
    const AiVideoPreflight unknown = preflightAiVideoRequest(
        profile, value, AiVideoServiceCapabilities{});
    require(unknown.valid && !unknown.unknowns.isEmpty(),
            QStringLiteral("未知限制必须明确呈现，但不能凭空阻止手工输入。"));
    SimulatedVideoAdapter estimator;
    const AiVideoPreflight withoutEstimate = preflightAiVideoRequest(
        profile, value, estimator.capabilities(profile));
    require(withoutEstimate.valid && withoutEstimate.unknowns.contains(
                QStringLiteral("服务支持预估，但尚未取得本次额度或费用估算结果。")),
            QStringLiteral("仅声明支持费用预估、没有本次报价时不应消除费用未知提示。"));
    require(withoutEstimate.constraints.contains(QStringLiteral("时长至多 10 秒"))
                && withoutEstimate.constraints.contains(QStringLiteral("每镜头候选至多 2 个"))
                && withoutEstimate.constraints.contains(QStringLiteral("图片参考至多 1 项"))
                && withoutEstimate.constraints.contains(QStringLiteral("画幅：9:16"))
                && withoutEstimate.constraints.contains(QStringLiteral("分辨率：720p"))
                && unknown.constraints.isEmpty(),
            QStringLiteral("有效请求未提供已知服务限制，或把未知限制当作了已知值。"));

    AiVideoGenerationRequest preferredReferences = request();
    preferredReferences.preferredReferenceElements = QString(4000, QChar(0x53C2));
    require(preflightAiVideoRequest(profile, preferredReferences,
                                    AiVideoServiceCapabilities{}).valid,
            QStringLiteral("4000 字以内的优先参考说明不应阻止请求。"));
    preferredReferences.preferredReferenceElements.append(QChar(0x8003));
    const AiVideoPreflight oversizedPreferredReferences = preflightAiVideoRequest(
        profile, preferredReferences, AiVideoServiceCapabilities{});
    require(!oversizedPreferredReferences.valid
                && oversizedPreferredReferences.blockers.contains(
                    QStringLiteral("优先参考说明不得超过 4000 个字符。")),
            QStringLiteral("超过 4000 字的优先参考说明仍允许提交。"));

    AiVideoGenerationRequest continuity = request();
    continuity.continuityIntent = QStringLiteral("intentional_change");
    const AiVideoPreflight missingContinuityNote = preflightAiVideoRequest(
        profile, continuity, AiVideoServiceCapabilities{});
    require(!missingContinuityNote.valid
                && missingContinuityNote.blockers.contains(
                    QStringLiteral("有意改变设定时，请说明人物状态、服装或环境的变化。")),
            QStringLiteral("有意改变连续性设定却未填写说明时仍允许提交。"));
    continuity.continuityChangeNote = QStringLiteral("主角本场换上深色外套。");
    require(preflightAiVideoRequest(profile, continuity, AiVideoServiceCapabilities{}).valid,
            QStringLiteral("填写有意变化说明后连续性意图仍被拒绝。"));
    continuity.continuityIntent = QStringLiteral("unknown_mode");
    require(!preflightAiVideoRequest(profile, continuity, AiVideoServiceCapabilities{}).valid,
            QStringLiteral("未知连续性意图仍允许提交。"));
    continuity.continuityIntent = QStringLiteral("intentional_change");
    continuity.continuityChangeNote = QString(2001, QLatin1Char('x'));
    require(!preflightAiVideoRequest(profile, continuity, AiVideoServiceCapabilities{}).valid,
            QStringLiteral("超长连续性变化说明仍允许提交。"));

    AiVideoServiceCapabilities limits;
    limits.visualTypes = {QStringLiteral("live_action")};
    limits.aspectRatios = {QStringLiteral("9:16")};
    limits.resolutions = {QStringLiteral("720p")};
    limits.minimumDurationSeconds = 4;
    limits.maximumDurationSeconds = 6;
    limits.maximumCandidates = 1;
    limits.maximumImageReferences = 1;
    limits.videoReferenceSupportKnown = true;
    limits.constraintsSource = QStringLiteral("测试限制");
    value.desiredDurationSeconds = 8;
    const AiVideoPreflight tooLong = preflightAiVideoRequest(profile, value, limits);
    require(!tooLong.valid && !tooLong.adjustments.isEmpty(),
            QStringLiteral("超出服务时长时未阻止提交或提供调整建议。"));

    value = request();
    value.desiredDurationSeconds = 5;
    value.visualType = QStringLiteral("animation_2d");
    const AiVideoPreflight unsupportedVisualType = preflightAiVideoRequest(
        profile, value, limits);
    require(!unsupportedVisualType.valid
                && unsupportedVisualType.adjustments.contains(
                    QStringLiteral("该服务支持的视觉类型：实拍感")),
            QStringLiteral("不支持的视觉类型没有列出服务可选类型。约束：%1；建议：%2；阻止项：%3")
                .arg(unsupportedVisualType.constraints.join(QStringLiteral(" | ")),
                     unsupportedVisualType.adjustments.join(QStringLiteral(" | ")),
                     unsupportedVisualType.blockers.join(QStringLiteral(" | "))));
    value.visualType = QStringLiteral("live_action");

    const QList<AiVideoReference> twoImageReferences{
        {newId(), QStringLiteral("character_reference"), QStringLiteral("image")},
        {newId(), QStringLiteral("style_reference"), QStringLiteral("image")}};
    const AiVideoPreflight tooManyImageReferences = preflightAiVideoRequest(
        profile, value, limits, twoImageReferences);
    require(!tooManyImageReferences.valid
                && tooManyImageReferences.adjustments.contains(
                    QStringLiteral("图片参考可减少至 1 项以内。")),
            QStringLiteral("已知图片参考上限超出后未阻止提交并给出调整建议。"));

    const QList<AiVideoReference> videoReference{
        {newId(), QStringLiteral("style_reference"), QStringLiteral("video")}};
    const AiVideoPreflight unsupportedReference = preflightAiVideoRequest(
        profile, value, limits, videoReference);
    require(!unsupportedReference.valid,
            QStringLiteral("服务不支持视频参考时仍允许提交。"));

    AiVideoServiceCapabilities videoReferenceLimits = limits;
    videoReferenceLimits.supportsVideoReferences = true;
    videoReferenceLimits.maximumVideoReferences = 1;
    const QList<AiVideoReference> twoVideoReferences{
        {newId(), QStringLiteral("style_reference"), QStringLiteral("video")},
        {newId(), QStringLiteral("motion_reference"), QStringLiteral("video")}};
    const AiVideoPreflight tooManyVideoReferences = preflightAiVideoRequest(
        profile, value, videoReferenceLimits, twoVideoReferences);
    require(!tooManyVideoReferences.valid
                && tooManyVideoReferences.adjustments.contains(
                    QStringLiteral("视频参考可减少至 1 项以内。")),
            QStringLiteral("已知视频参考上限超出后未阻止提交并给出调整建议。"));
    videoReferenceLimits.maximumVideoReferences = 0;
    const AiVideoPreflight unknownVideoReferenceLimit = preflightAiVideoRequest(
        profile, value, videoReferenceLimits, videoReference);
    require(unknownVideoReferenceLimit.valid
                && unknownVideoReferenceLimit.unknowns.contains(
                    QStringLiteral("服务视频参考数量上限未知。")),
            QStringLiteral("未核实的视频参考数量上限没有明确显示为未知。"));

    AiServiceProfile imageProfile = profile;
    imageProfile.capability = QStringLiteral("image");
    require(!preflightAiVideoRequest(imageProfile, request(), limits).valid,
            QStringLiteral("图片服务被错误接受为视频服务。"));

    AiVideoGenerationRequest comic = request();
    comic.visualType = QStringLiteral("dynamic_comic");
    comic.dynamicComicFrames = {QVariantMap{
        {QStringLiteral("durationSeconds"), 3},
        {QStringLiteral("motionElements"), QStringLiteral("角色抬头")},
        {QStringLiteral("stillElements"), QStringLiteral("远处建筑")},
        {QStringLiteral("dialogue"), QStringLiteral("你终于来了。")}}};
    require(preflightAiVideoRequest(profile, comic, AiVideoServiceCapabilities{}).valid,
            QStringLiteral("有效的动态漫画画格计划被拒绝。"));
    const QString frameImageId = newId();
    comic.dynamicComicFrames[0] = QVariantMap{
        {QStringLiteral("durationSeconds"), 3},
        {QStringLiteral("referenceAssetId"), frameImageId},
        {QStringLiteral("referenceAssetTitle"), QStringLiteral("画格原图")}};
    const QList<AiVideoReference> frameImage{
        {frameImageId, QStringLiteral("dynamic_comic_frame"), QStringLiteral("image"),
         QStringLiteral("png"), {}}};
    require(preflightAiVideoRequest(profile, comic, AiVideoServiceCapabilities{}, frameImage).valid,
            QStringLiteral("画格图片已纳入请求参考时，动态漫画契约应通过。"));
    require(!preflightAiVideoRequest(profile, comic, AiVideoServiceCapabilities{}).valid,
            QStringLiteral("画格引用图片未纳入请求参考时仍允许提交。"));
    const QList<AiVideoReference> frameVideo{
        {frameImageId, QStringLiteral("dynamic_comic_frame"), QStringLiteral("video"),
         QStringLiteral("mp4"), {}}};
    require(!preflightAiVideoRequest(profile, comic, AiVideoServiceCapabilities{}, frameVideo).valid,
            QStringLiteral("动态漫画画格错误接受了视频素材作为静态图片参考。"));
    comic.dynamicComicFrames[0] = QVariantMap{
        {QStringLiteral("durationSeconds"), 0}};
    require(!preflightAiVideoRequest(profile, comic, AiVideoServiceCapabilities{}).valid,
            QStringLiteral("无效的动态漫画画格时长未被拦截。"));
}

void verifyAdapterContract()
{
    SimulatedVideoAdapter adapter;
    const AiServiceProfile profile = videoProfile();
    QString providerTaskId;
    QString error;
    require(adapter.submit(profile, QStringLiteral("synthetic-secret"), request(),
                           &providerTaskId, &error), error);
    AiVideoJobSnapshot snapshot;
    require(adapter.poll(profile, QStringLiteral("synthetic-secret"), providerTaskId,
                         &snapshot, &error)
                && snapshot.normalizedStatus == QStringLiteral("succeeded")
                && snapshot.progress == 1.0,
            QStringLiteral("服务任务状态未规范化。"));
    QList<AiVideoCandidatePayload> candidates;
    require(adapter.fetchCandidates(profile, QStringLiteral("synthetic-secret"),
                                    providerTaskId, &candidates, &error)
                && candidates.size() == 1
                && candidates.first().format == QStringLiteral("mp4")
                && candidates.first().audioStatus == QStringLiteral("unknown"),
            QStringLiteral("服务候选元数据未通过 provider-neutral 契约。"));
    require(adapter.cancel(profile, QStringLiteral("synthetic-secret"), providerTaskId, &error)
                && adapter.poll(profile, QStringLiteral("synthetic-secret"), providerTaskId,
                                &snapshot, &error)
                && snapshot.normalizedStatus == QStringLiteral("cancelled"),
            QStringLiteral("模拟服务取消契约未能表达取消状态。"));
}

void verifyTaskAndCandidatePersistenceCodec()
{
    const QString batchId = newId();
    const QString shotId = newId();
    AiVideoTaskMetadata child;
    child.kind = QStringLiteral("shot");
    child.batchId = batchId;
    child.parentTaskId = newId();
    child.targetShotId = shotId;
    AiVideoTaskMetadata decoded;
    QString error;
    require(AiVideoTaskRecordCodec::decodeTaskMetadata(
                AiVideoTaskRecordCodec::encodeTaskMetadata(child),
                QStringLiteral("shot"), shotId, &decoded, &error)
                && decoded.batchId == batchId && decoded.parentTaskId == child.parentTaskId,
            error.isEmpty() ? QStringLiteral("视频子任务快照未能往返。") : error);
    require(!AiVideoTaskRecordCodec::decodeTaskMetadata(
                 AiVideoTaskRecordCodec::encodeTaskMetadata(child),
                 QStringLiteral("episode"), newId(), &decoded, &error),
            QStringLiteral("任务目标与作品稳定身份不一致时仍能读取。"));

    AiVideoCandidateRecord candidate;
    candidate.id = newId();
    candidate.mediaAssetId = newId();
    candidate.providerCandidateId = QStringLiteral("service-result-7");
    candidate.format = QStringLiteral("mp4");
    candidate.durationMilliseconds = 8000;
    candidate.audioStatus = QStringLiteral("unknown");
    candidate.reviewStatus = QStringLiteral("pending_review");
    candidate.rightsStatus = QStringLiteral("unknown");
    candidate.generatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    candidate.contextFingerprint = QString(64, QLatin1Char('a'));
    candidate.metadata.insert(QStringLiteral("source"), QStringLiteral("synthetic"));
    candidate.metadata.insert(QStringLiteral("continuityReview"), QJsonObject{
        {QStringLiteral("schemaVersion"), 1},
        {QStringLiteral("status"), QStringLiteral("intentional_change")},
        {QStringLiteral("reason"), QStringLiteral("本场时间跳转。")},
        {QStringLiteral("reviewedAt"), QDateTime::currentDateTimeUtc()
             .toString(Qt::ISODateWithMs)}});
    const QJsonArray encoded = AiVideoTaskRecordCodec::encodeCandidates({candidate});
    QList<AiVideoCandidateRecord> decodedCandidates;
    require(AiVideoTaskRecordCodec::decodeCandidates(encoded, &decodedCandidates, &error)
                && decodedCandidates.size() == 1
                && decodedCandidates.first().mediaAssetId == candidate.mediaAssetId
                && decodedCandidates.first().reviewStatus == QStringLiteral("pending_review")
                && decodedCandidates.first().metadata.value(QStringLiteral("continuityReview"))
                       .toObject().value(QStringLiteral("reason")).toString()
                       == QStringLiteral("本场时间跳转。"),
            error.isEmpty() ? QStringLiteral("视频候选快照未能往返。") : error);

    QJsonObject malformed = encoded.first().toObject();
    malformed.insert(QStringLiteral("format"), QStringLiteral("exe"));
    require(!AiVideoTaskRecordCodec::decodeCandidates({malformed}, &decodedCandidates, &error),
            QStringLiteral("不支持的视频格式候选未被拒绝。"));
    malformed = encoded.first().toObject();
    QJsonObject invalidContinuity = malformed.value(QStringLiteral("metadata")).toObject()
        .value(QStringLiteral("continuityReview")).toObject();
    invalidContinuity.insert(QStringLiteral("reason"), QString());
    QJsonObject candidateMetadata = malformed.value(QStringLiteral("metadata")).toObject();
    candidateMetadata.insert(QStringLiteral("continuityReview"), invalidContinuity);
    malformed.insert(QStringLiteral("metadata"), candidateMetadata);
    require(!AiVideoTaskRecordCodec::decodeCandidates({malformed}, &decodedCandidates, &error),
            QStringLiteral("无效的人工连续性复核记录仍被读取。"));
}

} // namespace

int main(int argc, char* argv[])
{
    QCoreApplication application(argc, argv);
    try {
        verifyPreflight();
        verifyAdapterContract();
        verifyTaskAndCandidatePersistenceCodec();
        std::cout << "PASS: video preflight and provider-neutral adapter contract\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
