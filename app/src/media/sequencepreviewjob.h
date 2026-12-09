#pragma once
#include "sequencepreviewplan.h"
#include "previewframemailbox.h"
#include "../project/projectdraft.h"
#include "../project/projectinfo.h"
#include <atomic>
#include <functional>

namespace sceneforge::media {
struct SequencePreviewWorkers { QString probe, mix, picture; };
// 单槽定位请求只保留最新目标；准备后的画面/PCM 复用，不修改作品或源裁剪。
struct SequencePreviewNavigation {
    std::atomic<qint64> requestedFrame{-1};
    std::atomic_bool loop{false};
};
struct SequencePreviewResult {
    bool success = false, cleanupFailed = false, supportConfirmationNeeded = false;
    QString error;
    QVariantMap report;
};
// 工作线程预备有界副本后，以实际设备已播放的采样位置选择画面。
SequencePreviewResult playSequencePreview(const project::ProjectInfo& project, const project::ProjectDraft& draft,
    const QString& version, const SequencePreviewPlan& plan, const SequencePreviewWorkers& workers,
    const std::atomic_bool& cancelled, const std::atomic_bool& paused, PreviewFrameMailbox* frames,
    const std::function<void(const QString&)>& phaseChanged, const QString& cacheRoot = {},
    SequencePreviewNavigation* navigation = nullptr, const QString& compatibilityConsent = {}, bool useVideoProxies = false,
    bool bypassAudioEffects = false);
} // 命名空间 sceneforge::media
