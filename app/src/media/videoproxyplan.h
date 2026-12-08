#pragma once
#include "decodedmediaprobe.h"

namespace sceneforge::media {
// 代理只降低画面尺寸；帧数、原生帧率、显示比例、位深和色彩语义保持。
// 声音和字幕继续引用原件，不在视频代理中混合或替换。
struct VideoProxyPlan {
    int maximumDimension = 0;
    int width = 0, height = 0;
    int aspectNumerator = 0, aspectDenominator = 1;
    bool operator==(const VideoProxyPlan&) const = default;
};
bool makeVideoProxyPlan(const DecodedStreamProbe& source, int maximumDimension, VideoProxyPlan* output, QString* error);
bool validateVideoProxyCorrespondence(const DecodedStreamProbe& source, const DecodedStreamProbe& proxy,
    const VideoProxyPlan& plan, QString* error);
} // 命名空间 sceneforge::media
