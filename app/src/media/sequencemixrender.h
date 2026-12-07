#pragma once
#include "sequencerendersnapshot.h"
#include <functional>
#include <memory>

namespace sceneforge::media {
struct SequenceMixReceipt {
    qint64 firstSample = 0, sampleCount = 0, byteCount = 0, clippedSamples = 0;
    double peak = 0;
    QString sha256;
};
// 仅向已登记的任务目录发布完整试听文件；失败时保留既有文件。
bool writeSequenceMixPreview(const SequenceRenderSnapshot& snapshot, qint64 firstSample, qint64 endSample,
    const QString& destination, std::shared_ptr<std::atomic_bool> cancelled,
    SequenceMixReceipt* output, QString* error, qint64 maximumBytes = 2LL * 1024 * 1024 * 1024,
    const std::function<void(qint64, qint64)>& progress = {});
} // 命名空间 sceneforge::media
