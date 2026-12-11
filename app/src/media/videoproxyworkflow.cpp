#include "videoproxyworkflow.h"
#include "videoproxyworker.h"
#include "verifiedmediasnapshot.h"
#include "decodedmediaprobeclient.h"
#include "mediacompatibility.h"
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QUuid>
#include <algorithm>

namespace sceneforge::media {
namespace {
bool fail(QString* error, const QString& message) { if (error) *error = message; return false; }
bool verifyReviewedSource(VerifiedMediaSnapshot& snapshot, const QString& root, const project::MediaAssetDraft& asset,
    const QString& worker, const VideoProxyReview& review, const std::atomic_bool& cancelled, QString* error)
{
    if (!snapshot.prepare(root, asset, 2LL * 1024 * 1024 * 1024, cancelled, error)) return false;
    DecodedStreamProbe actual;
    if (!probeMediaInWorker(worker, {snapshot.path(), asset.sha256, asset.fileSize, review.source.streamIndex}, cancelled, &actual, error)) return false;
    return (decodedProbeJson(actual) == decodedProbeJson(review.source)
        && videoProxyGeneratorDigest(worker, cancelled, error) == review.generatorDigest)
        || fail(error, QStringLiteral("原件或生成组件已变化，请重新检查代理方案。"));
}
bool verifyGenerator(const QString& worker, const QString& expected, const std::atomic_bool& cancelled, QString* error)
{
    return videoProxyGeneratorDigest(worker, cancelled, error) == expected
        || fail(error, QStringLiteral("代理生成组件已变化或核验被取消，请重新检查。"));
}
}
QString projectVideoProxyRoot(const QString& projectRoot)
{
    const QFileInfo info(projectRoot);
    if (!info.isAbsolute() || !info.isDir() || info.isSymLink() || info.isJunction()
        || QDir::fromNativeSeparators(projectRoot).startsWith("//")
        || info.absoluteFilePath().compare(info.canonicalFilePath(), Qt::CaseInsensitive) != 0) return {};
    return QDir(projectRoot).filePath("temp/video-proxies-v1");
}
bool inspectVideoProxy(const QString& projectRoot, const project::MediaAssetDraft& asset, const QString& worker,
    int streamIndex, int maximumDimension, const std::atomic_bool& cancelled, VideoProxyReview* output, QString* error)
{
    if (error) error->clear();
    const auto root = projectVideoProxyRoot(projectRoot);
    if (!output || root.isEmpty() || asset.mediaType != "video" || streamIndex < -1 || streamIndex > 255)
        return fail(error, QStringLiteral("请选择当前作品中的视频素材和有效媒体流。"));
    VerifiedMediaSnapshot snapshot; VideoProxyReview review;
    if (!snapshot.prepare(projectRoot, asset, 2LL * 1024 * 1024 * 1024, cancelled, error)) return false;
    MediaStreamInventory inventory;
    DecodedProbeRequest request{snapshot.path(), asset.sha256, asset.fileSize, std::max(0, streamIndex)};
    if (!inspectMediaStreamsInWorker(worker, request, cancelled, &inventory, error)) return false;
    review.streams = describeMediaStreams(inventory);
    if (streamIndex == -1) {
        const auto first = std::find_if(inventory.streams.cbegin(), inventory.streams.cend(), [](const auto& stream) {
            return stream.type == "video" && stream.decoderAvailable && !stream.attachedPicture;
        });
        if (first == inventory.streams.cend()) return fail(error, QStringLiteral("素材不含可生成代理的视频流。"));
        request.streamIndex = first->index;
    }
    review.generatorDigest = videoProxyGeneratorDigest(worker, cancelled, error);
    if (review.generatorDigest.isEmpty() || !probeMediaInWorker(worker, request, cancelled, &review.source, error)
        || !makeVideoProxyPlan(review.source, maximumDimension, &review.plan, error)) return false;
    VideoProxyRecord record;
    const auto state = loadVideoProxyRecord(root, asset.id, request.streamIndex, &record, error);
    if (state == VideoProxyStoreState::Invalid) return false;
    if (state == VideoProxyStoreState::Missing) {
        review.state = "missing"; review.detail = QStringLiteral("此视频流尚未生成代理。确认方案后可生成。");
    } else {
        review.existing = record;
        if (decodedProbeJson(record.source) != decodedProbeJson(review.source) || record.generatorDigest != review.generatorDigest) {
            review.state = "stale"; review.detail = QStringLiteral("原件解码依据或生成组件已变化，旧代理已失效，请重新生成。");
        } else {
            QString payloadError;
            if (verifyStoredVideoProxy(root, record, cancelled, &payloadError)) {
                review.state = "ready"; review.detail = QStringLiteral("已登记代理与当前原件、帧数、帧率、色彩和显示比例对应，文件摘要核验通过。");
            } else {
                const QFileInfo payload(storedVideoProxyPath(root, record));
                review.state = !payload.exists() && !payload.isSymLink() && !payload.isJunction() ? "payload_missing" : "payload_invalid";
                review.detail = payloadError;
            }
        }
    }
    if (!snapshot.verifyOriginal(cancelled, error) || !verifyGenerator(worker, review.generatorDigest, cancelled, error) || cancelled.load()) return false;
    *output = std::move(review); return true;
}
bool generateReviewedVideoProxy(const QString& projectRoot, const project::MediaAssetDraft& asset, const QString& worker,
    const VideoProxyReview& review, const std::atomic_bool& cancelled, VideoProxyRecord* output, QString* error)
{
    if (error) error->clear();
    if (!output) return fail(error, QStringLiteral("缺少代理登记输出。"));
    VerifiedMediaSnapshot original;
    if (!verifyReviewedSource(original, projectRoot, asset, worker, review, cancelled, error)) return false;
    GeneratedVideoProxy generated;
    // 编码及完整解码核验的预算随素材时长增长，避免固定三分钟误拒长素材。
    // 仍保留有限上界和工作进程的即时取消路径。
    const auto durationSamples = FrameTime(review.source.frameRate).sampleAt(review.source.frameCount, 48000);
    const auto durationMilliseconds = (durationSamples + 47) / 48;
    const auto timeout = int(std::clamp<qint64>(180000 + durationMilliseconds * 4,
        180000, maximumMediaWorkerTimeoutMilliseconds));
    const DecodedProbeRequest request{original.path(), asset.sha256, asset.fileSize, review.source.streamIndex, timeout};
    if (!generated.prepare(worker, request, review.source, review.plan.maximumDimension, review.generatorDigest, cancelled, error)) return false;
    const VideoProxyRecord record{QUuid::createUuid().toString(QUuid::WithoutBraces), asset.id,
        QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs), review.generatorDigest, review.source, generated.probe(), review.plan};
    const VideoProxySaveGuard guard{true, review.existing, [&](QString* failure) {
        return original.verifyOriginal(cancelled, failure)
            && verifyGenerator(worker, review.generatorDigest, cancelled, failure);
    }};
    if (!saveVideoProxy(projectVideoProxyRoot(projectRoot), record, generated.path(), cancelled, error, guard)) return false;
    *output = record; return true;
}
bool reconnectReviewedVideoProxy(const QString& projectRoot, const project::MediaAssetDraft& asset, const QString& worker,
    const VideoProxyReview& review, const QString& selectedPath, const std::atomic_bool& cancelled, QString* error)
{
    if (!review.existing || review.state != "payload_missing")
        return fail(error, QStringLiteral("只有登记仍有效且副本缺失时才能重连，请先重新检查。"));
    VerifiedMediaSnapshot original;
    if (!verifyReviewedSource(original, projectRoot, asset, worker, review, cancelled, error)) return false;
    return reconnectVideoProxy(projectVideoProxyRoot(projectRoot), *review.existing, selectedPath, cancelled, error, [&](QString* failure) {
        return original.verifyOriginal(cancelled, failure)
            && verifyGenerator(worker, review.generatorDigest, cancelled, failure);
    });
}
} // 命名空间 sceneforge::media
