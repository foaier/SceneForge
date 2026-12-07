#pragma once
#include "decodedmediaprobe.h"

namespace sceneforge::media {
struct DecodedWaveResult {
    DecodedStreamProbe source;
    QString sha256;
    qint64 fileSize = 0;
};
// 工作进程接口：保留实际解码采样率、声道顺序和完整样本区间，写为交错 float32 WAV。
// 不重采样、不裁掉压缩填充、不覆盖旧目标；仅支持已验证的 8–96 kHz 单/双声道。
// outputPath 应位于任务独占目录，后续按原始采样入出点裁剪再使用 PcmResampler。
bool writeDecodedWaveCache(const DecodedProbeRequest& request, const DecodedStreamProbe& expected,
    const QString& outputPath, qint64 maximumBytes, const std::atomic_bool& cancelled,
    DecodedWaveResult* output, QString* error, const std::function<void(qint64)>& progress = {});
} // 命名空间 sceneforge::media
