#pragma once
#include "decodedmediaprobe.h"
struct AVFrame;

namespace sceneforge::media {
// 仅在工作进程使用；回调只能读取当前帧，不能保存裸指针。
using AvDecodedFrameVisitor = std::function<void(const AVFrame*, const DecodedStreamProbe&)>;
bool decodeMediaFrames(const DecodedProbeRequest& request, const std::atomic_bool& cancelled,
    DecodedStreamProbe* output, QString* error, const std::function<void(qint64)>& progress,
    const AvDecodedFrameVisitor& visitor);
} // 命名空间 sceneforge::media
