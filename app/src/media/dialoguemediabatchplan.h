#pragma once
#include "dialoguemediabatchjob.h"

namespace sceneforge::project { class ProjectController; }
namespace sceneforge::media {
struct DialogueMediaBatchPlan {
    QVariantMap baseline;
    QList<DialogueMediaBatchEntry> entries;
};
DialogueMediaBatchPlan planDialogueMediaBatch(const project::ProjectController& projects, const QString& language, bool signalOnly = false);
DialogueMediaBatchPlan planFormalSubtitleBatch(const project::ProjectController& projects, const QString& language,
                                             const QVariantMap& videoByShot);
} // 命名空间 sceneforge::media
