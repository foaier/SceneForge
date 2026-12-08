#pragma once
#include "sequencegraphic.h"

namespace sceneforge::project {
// 改入点保留内容时间，移位不调用此函数；失败抛出异常且片段保持原状。
void trimSequenceGraphic(SequenceGraphicClip* clip, media::FrameBoundary start, media::FrameBoundary end);
}
