#pragma once
#include "previewframemailbox.h"
#include "../project/projectdraft.h"
#include <atomic>
#include <functional>

namespace sceneforge::media {
struct SoundMixPreviewResult {
    bool success = false;
    bool cleanupFailed = false;
    QString error;
    QVariantMap report;
};
// 声音坐标与选定视频首帧的对应关系由用户确认；不拼接或推测镜头时间线。
SoundMixPreviewResult playSoundMixPreview(const QString& root, const QVariantMap& plan,
    const project::MediaAssetDraft& video, qint64 firstFrame, qint64 endFrame,
    const std::atomic_bool& cancelled, PreviewFrameMailbox* frames,
    const std::function<void(const QString&)>& phaseChanged);
}
