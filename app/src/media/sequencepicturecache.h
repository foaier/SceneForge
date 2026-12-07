#pragma once
#include "sequencepicture.h"

namespace sceneforge::media {
// 只保存可重建的显示帧，不保存作品正文、原件路径或旧任务请求。
struct SequencePictureCacheOptions {
    QString root;
    QByteArray rendererDigest;
    qint64 maximumBytes = 4LL * 1024 * 1024 * 1024;
};
enum class SequenceCacheRead { Miss, Hit, Unavailable, Damaged };
QString defaultSequencePictureCacheRoot();
QByteArray sequenceRendererDigest(const QString& worker, const std::atomic_bool& cancelled);
QByteArray sequencePictureCacheKey(const SequencePictureRequest& request, const QByteArray& rendererDigest);
SequenceCacheRead restoreSequencePictures(const SequencePictureCacheOptions& options, const QByteArray& key,
    const SequencePictureRequest& request, const QString& destination, const std::atomic_bool& cancelled,
    SequencePictureReceipt* receipt);
bool storeSequencePictures(const SequencePictureCacheOptions& options, const QByteArray& key,
    const SequencePictureRequest& request, const QString& source, const SequencePictureReceipt& receipt,
    const std::atomic_bool& cancelled);
bool clearSequencePictureCache(const QString& root, QString* error);
} // 命名空间 sceneforge::media
