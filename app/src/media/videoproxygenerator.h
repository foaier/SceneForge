#pragma once
#include "videoproxyplan.h"

namespace sceneforge::media {
struct VideoProxyResult {
    DecodedStreamProbe source, proxy;
    VideoProxyPlan plan;
};
bool writeVideoProxy(const DecodedProbeRequest& request, const DecodedStreamProbe& expected,
    int maximumDimension, const QString& outputPath, qint64 maximumBytes, const std::atomic_bool& cancelled,
    VideoProxyResult* output, QString* error, const std::function<void(qint64)>& progress = {});
} // 命名空间 sceneforge::media
