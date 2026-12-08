#pragma once
#include "sequencepicture.h"
#include "sequencesubtitleoverlay.h"

namespace sceneforge::media {
bool validateSequenceSubtitleFonts(const QList<SequenceSubtitleOverlay>& overlays, QString* error);
// 在真实 RGBA64 画面合成；失败不修改调用方帧，活动区间按精确时间的半开范围判定。
bool compositeSequenceSubtitles(const QList<SequenceSubtitleOverlay>& overlays, FrameRate rate,
    SequenceVideoFrame* frame, QString* error);
}
