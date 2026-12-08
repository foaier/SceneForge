#pragma once
#include "sequencepicture.h"

namespace sceneforge::media {
class SequenceImageRenderer;
// 在已转换的 sRGB 十六位画面上绘制标题与形状；不写入来源媒体。
bool validateSequenceGraphicFonts(const project::EditSequenceDraft& sequence, QString* error);
bool compositeSequenceGraphics(const project::EditSequenceDraft& sequence, SequenceVideoFrame* frame, QString* error,
    SequenceImageRenderer* images = nullptr);
}
