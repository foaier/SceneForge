#pragma once
#include "videoproxystore.h"
#include "../project/projectdraft.h"
#include <QVariantMap>

namespace sceneforge::media {
struct VideoProxyReview {
    DecodedStreamProbe source;
    VideoProxyPlan plan;
    QString generatorDigest, state, detail;
    QVariantList streams;
    std::optional<VideoProxyRecord> existing;
};
// 代理是作品内可重建缓存；备份、作品复制和资料包沿用 temp/ 排除规则。
QString projectVideoProxyRoot(const QString& projectRoot);
bool inspectVideoProxy(const QString& projectRoot, const project::MediaAssetDraft& asset, const QString& worker,
    int streamIndex, int maximumDimension, const std::atomic_bool& cancelled, VideoProxyReview* output, QString* error);
bool generateReviewedVideoProxy(const QString& projectRoot, const project::MediaAssetDraft& asset, const QString& worker,
    const VideoProxyReview& review, const std::atomic_bool& cancelled, VideoProxyRecord* output, QString* error);
bool reconnectReviewedVideoProxy(const QString& projectRoot, const project::MediaAssetDraft& asset, const QString& worker,
    const VideoProxyReview& review, const QString& selectedPath, const std::atomic_bool& cancelled, QString* error);
QVariantMap describeVideoProxyReview(const project::MediaAssetDraft& asset, const VideoProxyReview& review);
} // 命名空间 sceneforge::media
