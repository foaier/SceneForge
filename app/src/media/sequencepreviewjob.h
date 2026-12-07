#pragma once
#include "sequencepreviewplan.h"
#include "previewframemailbox.h"
#include "../project/projectdraft.h"
#include "../project/projectinfo.h"
#include <atomic>
#include <functional>

namespace sceneforge::media {
struct SequencePreviewWorkers { QString probe, mix, picture; };
struct SequencePreviewResult {
    bool success = false, cleanupFailed = false;
    QString error;
    QVariantMap report;
};
// 工作线程预备有界副本后，以实际设备已播放的采样位置选择画面。
SequencePreviewResult playSequencePreview(const project::ProjectInfo& project, const project::ProjectDraft& draft,
    const QString& version, const SequencePreviewPlan& plan, const SequencePreviewWorkers& workers,
    const std::atomic_bool& cancelled, const std::atomic_bool& paused, PreviewFrameMailbox* frames,
    const std::function<void(const QString&)>& phaseChanged, const QString& cacheRoot = {});
} // 命名空间 sceneforge::media
