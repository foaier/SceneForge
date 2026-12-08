#include "videoproxyworkflow.h"

namespace sceneforge::media {
QVariantMap describeVideoProxyReview(const project::MediaAssetDraft& asset, const VideoProxyReview& review)
{
    const auto& source = review.source;
    QVariantMap result{{"assetId", asset.id}, {"sourceName", asset.sourceName}, {"streamIndex", source.streamIndex},
        {"state", review.state}, {"detail", review.detail}, {"maximumDimension", review.plan.maximumDimension},
        {"canReconnect", review.state == "payload_missing"}, {"hasProxy", review.existing.has_value()},
        {"summary", QStringLiteral("原件：%1 × %2；%3/%4 帧/秒；%5 帧\n拟生成：%6 × %7；像素比例 %8:%9\n仅缩小视频，不提高分辨率；声音、字幕仍使用原件。")
            .arg(source.width).arg(source.height).arg(source.frameRate.numerator).arg(source.frameRate.denominator).arg(source.frameCount)
            .arg(review.plan.width).arg(review.plan.height).arg(review.plan.aspectNumerator).arg(review.plan.aspectDenominator)},
        {"storage", QStringLiteral("保存在本作品 temp/video-proxies-v1 中；复制作品、备份和资料包不携带代理。原件保持不变。单文件最多 2 GiB，目录最多 8 GiB／4096 项。")}};
    if (review.existing) {
        const auto& record = *review.existing;
        result["currentProxy"] = QStringLiteral("现有代理：%1 × %2；%3 字节；生成于 %4\n重新生成会替换当前登记；可检查并清理已被替代的旧副本。")
            .arg(record.proxy.width).arg(record.proxy.height).arg(record.proxy.fileSize).arg(record.createdAt);
    }
    return result;
}
} // 命名空间 sceneforge::media
