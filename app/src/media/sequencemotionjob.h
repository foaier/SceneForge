#pragma once
#include "sequencemotionrequest.h"
#include "../project/projectdraft.h"
#include "../project/projectinfo.h"
#include <QVariantMap>
#include <atomic>

namespace sceneforge::media {
struct SequenceMotionWorkers {
    QString probe, motion;
    int timeoutMilliseconds = 180000;
};
struct SequenceMotionOutcome {
    bool success = false, confirmationNeeded = false;
    QString error;
    QVariantMap compatibility;
    SequenceMotionResult analysis;
    QByteArray requestSha256;
};
// 输入为已构造的原素材范围计划。结果只留作候选，调用方复核作品修订后才能确认写入。
SequenceMotionOutcome analyzeSequenceMotionInput(const project::ProjectInfo& project, const project::ProjectDraft& draft,
    const QString& version, const FrameMotionSettings& settings, int maximumDimension, const SequenceMotionWorkers& workers,
    const std::atomic_bool& cancelled, const QString& consent = {});
}
