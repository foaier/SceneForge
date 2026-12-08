#pragma once
#include "../project/projectdraft.h"
#include "../project/projectinfo.h"
#include <QVariantMap>
#include <atomic>

namespace sceneforge::media {
struct SequenceEffectReferenceWorkers {
    QString probe, picture;
    int timeoutMilliseconds = 120000;
};
struct SequenceEffectReferenceResult {
    bool success = false, confirmationNeeded = false;
    QString imageSource, error;
    QVariantMap compatibility;
};
// 只读取已裁为一帧的效果输入计划；不混音、不使用代理、不写入作品或持久缓存。
SequenceEffectReferenceResult renderSequenceEffectReference(const project::ProjectInfo& project,
    const project::ProjectDraft& draft, const QString& version, const SequenceEffectReferenceWorkers& workers,
    const std::atomic_bool& cancelled, const QString& consent = {});
} // 命名空间 sceneforge::media
