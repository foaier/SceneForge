#include "aivideogenerationcontract.h"

#include <QHash>
#include <QJsonDocument>
#include <QSet>
#include <QUuid>

namespace sceneforge::ai {
namespace {

bool isUuid(const QString& value)
{
    return !value.isEmpty() && !QUuid::fromString(value).isNull();
}

bool validMediaType(const QString& mediaType)
{
    return mediaType == QStringLiteral("image") || mediaType == QStringLiteral("video");
}

} // namespace

AiVideoPreflight preflightAiVideoRequest(
    const AiServiceProfile& profile,
    const AiVideoGenerationRequest& request,
    const AiVideoServiceCapabilities& capabilities,
    const QList<AiVideoReference>& references)
{
    AiVideoPreflight result;
    QString profileError;
    if (!profile.isValid(&profileError) || profile.capability != QStringLiteral("video")) {
        result.blockers.append(profileError.isEmpty()
                                   ? QStringLiteral("所选服务档案不支持视频生成。")
                                   : profileError);
    }
    if (!isUuid(request.projectId) || !isUuid(request.episodeId)
        || !isUuid(request.sceneId) || !isUuid(request.shotId)) {
        result.blockers.append(QStringLiteral("作品、剧集、场次和镜头必须使用有效的稳定身份。"));
    }
    if (request.visualType != QStringLiteral("live_action")
        && request.visualType != QStringLiteral("animation_2d")
        && request.visualType != QStringLiteral("animation_3d")
        && request.visualType != QStringLiteral("dynamic_comic")) {
        result.blockers.append(QStringLiteral("视觉类型无效。"));
    }
    if (request.prompt.trimmed().isEmpty() || request.prompt.size() > 100000) {
        result.blockers.append(QStringLiteral("生成要求不能为空，且不得超过 100000 个字符。"));
    }
    if (request.continuityIntent != QStringLiteral("maintain")
        && request.continuityIntent != QStringLiteral("intentional_change")) {
        result.blockers.append(QStringLiteral("连续性意图无效。"));
    } else if (request.continuityIntent == QStringLiteral("intentional_change")
               && request.continuityChangeNote.trimmed().isEmpty()) {
        result.blockers.append(QStringLiteral("有意改变设定时，请说明人物状态、服装或环境的变化。"));
    }
    if (request.continuityChangeNote.size() > 2000) {
        result.blockers.append(QStringLiteral("连续性变化说明不得超过 2000 个字符。"));
    }
    if (request.preferredReferenceElements.size() > 4000) {
        result.blockers.append(QStringLiteral("优先参考说明不得超过 4000 个字符。"));
    }
    if (request.desiredDurationSeconds < 0 || request.desiredDurationSeconds > 600) {
        result.blockers.append(QStringLiteral("目标时长必须为 0（未指定）或 1–600 秒。"));
    }
    if (request.candidateCount < 1 || request.candidateCount > 8) {
        result.blockers.append(QStringLiteral("候选数量必须为 1–8。"));
    }
    if (request.dynamicComicFrames.size() > 64) {
        result.blockers.append(QStringLiteral("动态漫画画格序列最多包含 64 个画格。"));
    }
    int frameDurationTotal = 0;
    for (const QVariant& frameValue : request.dynamicComicFrames) {
        const QVariantMap frame = frameValue.toMap();
        const int duration = frame.value(QStringLiteral("durationSeconds")).toInt();
        const QString frameReferenceId = frame.value(QStringLiteral("referenceAssetId")).toString();
        if (duration < 1 || duration > 600
            || frame.value(QStringLiteral("motionElements")).toString().size() > 4000
            || frame.value(QStringLiteral("stillElements")).toString().size() > 4000
            || frame.value(QStringLiteral("dialogue")).toString().size() > 4000
            || (!frameReferenceId.isEmpty() && !isUuid(frameReferenceId))
            || frame.value(QStringLiteral("referenceAssetTitle")).toString().size() > 512) {
            result.blockers.append(QStringLiteral("动态漫画画格的时长、动作、静止元素或台词无效。"));
            break;
        }
        frameDurationTotal += duration;
    }
    if (frameDurationTotal > 600) {
        result.blockers.append(QStringLiteral("动态漫画画格累计时长不得超过 600 秒。"));
    }
    if (request.visualType == QStringLiteral("dynamic_comic")
        && request.desiredDurationSeconds > 0 && frameDurationTotal > 0
        && frameDurationTotal != request.desiredDurationSeconds) {
        result.warnings.append(QStringLiteral("画格时长合计与目标镜头时长不同；请在发送前核对。"));
    }
    if (request.contextManifest.size() > 128
        || QJsonDocument::fromVariant(request.contextManifest).toJson().size() > 1000000) {
        result.blockers.append(QStringLiteral("上下文清单字段过多，无法安全提交。"));
    }

    QSet<QString> referenceIds;
    QHash<QString, QString> referenceMediaTypes;
    int imageCount = 0;
    int videoCount = 0;
    for (const AiVideoReference& reference : references) {
        if (!isUuid(reference.assetId) || reference.role.trimmed().isEmpty()
            || !validMediaType(reference.mediaType) || referenceIds.contains(reference.assetId)) {
            result.blockers.append(QStringLiteral("参考素材身份、用途或媒体类型无效。"));
            break;
        }
        referenceIds.insert(reference.assetId);
        referenceMediaTypes.insert(reference.assetId, reference.mediaType);
        reference.mediaType == QStringLiteral("image") ? ++imageCount : ++videoCount;
    }
    if (request.visualType == QStringLiteral("dynamic_comic")) {
        for (const QVariant& frameValue : request.dynamicComicFrames) {
            const QString frameReferenceId = frameValue.toMap()
                .value(QStringLiteral("referenceAssetId")).toString();
            if (!frameReferenceId.isEmpty()
                && (!referenceIds.contains(frameReferenceId)
                    || referenceMediaTypes.value(frameReferenceId) != QStringLiteral("image"))) {
                result.blockers.append(QStringLiteral("动态漫画画格引用必须包含在本次已选图片参考中。"));
                break;
            }
        }
    }

    const QHash<QString, QString> visualTypeNames{
        {QStringLiteral("live_action"), QStringLiteral("实拍感")},
        {QStringLiteral("animation_2d"), QStringLiteral("2D 动画")},
        {QStringLiteral("animation_3d"), QStringLiteral("3D 动画")},
        {QStringLiteral("dynamic_comic"), QStringLiteral("动态漫画")}};
    QStringList supportedTypes;
    for (const QString& type : capabilities.visualTypes) {
        if (visualTypeNames.contains(type)) supportedTypes.append(visualTypeNames.value(type));
    }
    if (!supportedTypes.isEmpty()) {
        result.constraints.append(QStringLiteral("视觉类型：%1")
                                      .arg(supportedTypes.join(QStringLiteral("、"))));
    }
    if (!capabilities.aspectRatios.isEmpty()) {
        result.constraints.append(QStringLiteral("画幅：%1")
                                      .arg(capabilities.aspectRatios.join(QStringLiteral("、"))));
    }
    if (!capabilities.resolutions.isEmpty()) {
        result.constraints.append(QStringLiteral("分辨率：%1")
                                      .arg(capabilities.resolutions.join(QStringLiteral("、"))));
    }
    if (capabilities.minimumDurationSeconds > 0) {
        result.constraints.append(QStringLiteral("时长至少 %1 秒").arg(capabilities.minimumDurationSeconds));
    }
    if (capabilities.maximumDurationSeconds > 0) {
        result.constraints.append(QStringLiteral("时长至多 %1 秒").arg(capabilities.maximumDurationSeconds));
    }
    if (capabilities.maximumCandidates > 0) {
        result.constraints.append(QStringLiteral("每镜头候选至多 %1 个").arg(capabilities.maximumCandidates));
    }
    if (capabilities.maximumImageReferences > 0) {
        result.constraints.append(QStringLiteral("图片参考至多 %1 项").arg(capabilities.maximumImageReferences));
    }
    if (capabilities.videoReferenceSupportKnown) {
        if (!capabilities.supportsVideoReferences) {
            result.constraints.append(QStringLiteral("不支持视频参考"));
        } else if (capabilities.maximumVideoReferences > 0) {
            result.constraints.append(QStringLiteral("视频参考至多 %1 项")
                                          .arg(capabilities.maximumVideoReferences));
        }
    }
    if (!capabilities.visualTypes.isEmpty()
        && !capabilities.visualTypes.contains(request.visualType)) {
        result.blockers.append(QStringLiteral("所选服务不支持当前视觉类型。"));
        if (!supportedTypes.isEmpty()) {
            result.adjustments.append(QStringLiteral("该服务支持的视觉类型：%1")
                                          .arg(supportedTypes.join(QStringLiteral("、"))));
        }
    } else if (capabilities.visualTypes.isEmpty()) {
        result.unknowns.append(QStringLiteral("服务对当前视觉类型的支持情况未知。"));
    }
    if (!capabilities.aspectRatios.isEmpty() && !request.aspectRatio.isEmpty()
        && !capabilities.aspectRatios.contains(request.aspectRatio)) {
        result.blockers.append(QStringLiteral("所选服务不支持目标画幅。"));
        result.adjustments.append(QStringLiteral("可选画幅：%1")
                                      .arg(capabilities.aspectRatios.join(QStringLiteral("、"))));
    }
    if (!capabilities.resolutions.isEmpty() && !request.resolution.isEmpty()
        && !capabilities.resolutions.contains(request.resolution)) {
        result.blockers.append(QStringLiteral("所选服务不支持目标分辨率。"));
        result.adjustments.append(QStringLiteral("可选分辨率：%1")
                                      .arg(capabilities.resolutions.join(QStringLiteral("、"))));
    }
    if (!request.aspectRatio.isEmpty() && capabilities.aspectRatios.isEmpty()) {
        result.unknowns.append(QStringLiteral("服务对目标画幅的支持情况未知。"));
    }
    if (!request.resolution.isEmpty() && capabilities.resolutions.isEmpty()) {
        result.unknowns.append(QStringLiteral("服务对目标分辨率的支持情况未知。"));
    }
    if (request.desiredDurationSeconds > 0) {
        if (capabilities.minimumDurationSeconds > 0
            && request.desiredDurationSeconds < capabilities.minimumDurationSeconds) {
            result.blockers.append(QStringLiteral("目标时长低于服务已知最小时长。"));
            result.adjustments.append(QStringLiteral("目标时长可调整至至少 %1 秒。")
                                          .arg(capabilities.minimumDurationSeconds));
        }
        if (capabilities.maximumDurationSeconds > 0
            && request.desiredDurationSeconds > capabilities.maximumDurationSeconds) {
            result.blockers.append(QStringLiteral("目标时长超过服务已知最大时长。"));
            result.adjustments.append(QStringLiteral("可拆分镜头，或调整至不超过 %1 秒。")
                                          .arg(capabilities.maximumDurationSeconds));
        }
    }
    if (capabilities.maximumCandidates > 0
        && request.candidateCount > capabilities.maximumCandidates) {
        result.blockers.append(QStringLiteral("候选数量超过服务已知上限。"));
        result.adjustments.append(QStringLiteral("将候选数量调整至 %1 个以内。")
                                      .arg(capabilities.maximumCandidates));
    }
    if (capabilities.maximumImageReferences > 0
        && imageCount > capabilities.maximumImageReferences) {
        result.blockers.append(QStringLiteral("图片参考数量超过服务已知上限。"));
        result.adjustments.append(QStringLiteral("图片参考可减少至 %1 项以内。")
                                      .arg(capabilities.maximumImageReferences));
    } else if (imageCount > 0 && capabilities.maximumImageReferences <= 0) {
        result.unknowns.append(QStringLiteral("服务图片参考数量上限未知。"));
    }
    if (videoCount > 0) {
        if (capabilities.videoReferenceSupportKnown && !capabilities.supportsVideoReferences) {
            result.blockers.append(QStringLiteral("所选服务不支持视频参考输入。"));
        } else if (!capabilities.videoReferenceSupportKnown) {
            result.unknowns.append(QStringLiteral("服务是否接受视频参考输入尚未确认。"));
        } else if (capabilities.maximumVideoReferences > 0
                   && videoCount > capabilities.maximumVideoReferences) {
            result.blockers.append(QStringLiteral("视频参考数量超过服务已知上限。"));
            result.adjustments.append(QStringLiteral("视频参考可减少至 %1 项以内。")
                                          .arg(capabilities.maximumVideoReferences));
        } else if (capabilities.maximumVideoReferences <= 0) {
            result.unknowns.append(QStringLiteral("服务视频参考数量上限未知。"));
        }
    }

    if (capabilities.constraintsSource.trimmed().isEmpty()) {
        result.unknowns.append(QStringLiteral("服务限制来源尚未核验。"));
    }
    if (capabilities.minimumDurationSeconds <= 0 || capabilities.maximumDurationSeconds <= 0) {
        result.unknowns.append(QStringLiteral("服务时长范围未知。"));
    }
    if (capabilities.maximumCandidates <= 0) {
        result.unknowns.append(QStringLiteral("服务候选数量上限未知。"));
    }
    // 能力标志不等于本次请求的报价；未取得实际估算结果前必须保留未知提示。
    result.unknowns.append(capabilities.canEstimateUsage
        ? QStringLiteral("服务支持预估，但尚未取得本次额度或费用估算结果。")
        : QStringLiteral("本次额度或费用无法由服务预估。"));
    if (!capabilities.supportsCancellation) {
        result.warnings.append(QStringLiteral("服务取消能力未确认；提交后可能只能停止本地等待。"));
    }
    if (request.aspectRatio.isEmpty() || request.resolution.isEmpty()) {
        result.unknowns.append(QStringLiteral("未指定画幅或分辨率时将使用服务默认值。"));
    }
    result.valid = result.blockers.isEmpty();
    return result;
}

} // namespace sceneforge::ai
