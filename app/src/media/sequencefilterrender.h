#pragma once
#include "../project/sequencevideoeffect.h"
#include <QImage>
namespace sceneforge::media {
// 将原素材坐标的滤镜参数转换为当前处理画面的像素尺度。
bool renderSequenceImageFilter(const QImage& input, const project::SequenceVideoEffect& effect,
    qint64 sourceFrame, QImage* output, QString* error);
} // 命名空间 sceneforge::media
