#pragma once

#include <QImage>
#include <QString>
#include <cstdint>

namespace sceneforge::media {

enum class VideoTransitionStyle { Dissolve, FadeThroughBlack, WipeLeft, WipeRight, WipeUp, WipeDown };

// 两端帧使用相同显示色彩与尺寸。首尾精确保留端点，中间按预乘 alpha 混合，避免透明边缘染色。
// 仅创建结果帧，不修改输入；调用方负责来源、剪辑区间与资源预算。
bool mixTransitionFrames(const QImage& before, const QImage& after, VideoTransitionStyle style,
                         std::int64_t frame, std::int64_t frameCount, QImage* output, QString* error);

} // 命名空间 sceneforge::media
