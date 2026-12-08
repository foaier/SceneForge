#pragma once

#include "framemotion.h"
#include <QImage>
#include <atomic>
#include <memory>

namespace sceneforge::media {
// 按原素材帧顺序分析；随机播放只使用保存后的结果，不能复用这个有状态对象。
class FrameMotionAnalysis final {
public:
    FrameMotionAnalysis();
    ~FrameMotionAnalysis();
    FrameMotionAnalysis(const FrameMotionAnalysis&) = delete;
    FrameMotionAnalysis& operator=(const FrameMotionAnalysis&) = delete;
    bool initialize(const QImage& image, qint64 sourceFrame, const FrameMotionSettings& settings,
        FrameMotionObservation* output, QString* error, const std::atomic_bool* cancelled = nullptr);
    bool advance(const QImage& image, qint64 sourceFrame, FrameMotionObservation* output,
        QString* error, const std::atomic_bool* cancelled = nullptr);
private:
    struct State;
    std::unique_ptr<State> m_state;
};
} // 命名空间 sceneforge::media
