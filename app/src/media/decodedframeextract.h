#pragma once
#include "decodedmediaprobe.h"

namespace sceneforge::media {
struct DecodedFrameResult {
    DecodedStreamProbe source;
    qint64 frameIndex = -1;
    int width = 0;
    int height = 0;
    QString sha256;
    qint64 fileSize = 0;
};

// 工作进程接口：完整解码已核验视频流，提取一个 RGBA PNG；不修改原件。
bool writeDecodedFramePng(const DecodedProbeRequest& request, const DecodedStreamProbe& expected,
    qint64 frameIndex, const QString& outputPath, qint64 maximumBytes, const std::atomic_bool& cancelled,
    DecodedFrameResult* output, QString* error, const std::function<void(qint64)>& progress = {});
} // namespace sceneforge::media
