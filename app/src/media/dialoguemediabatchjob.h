#pragma once
#include "dialoguemediacheckjob.h"
#include <functional>

namespace sceneforge::media {
struct DialogueMediaBatchEntry {
    QVariantMap row;
    DialogueMediaCheckInput input;
    QVariantMap cue;
    QVariantMap formalSubtitle;
    bool ready = false;
    bool signalOnly = false;
};
struct DialogueMediaBatchResult {
    QVariantList rows;
    bool finalVerificationComplete = false;
};
// 回调在工作线程执行，只发布值副本；负序号表示正在复核本批原件。
using DialogueMediaBatchProgress = std::function<void(int, const QVariantMap&)>;
DialogueMediaBatchResult checkDialogueMediaBatch(const QList<DialogueMediaBatchEntry>& entries,
    const std::atomic_bool& cancelled, const DialogueMediaBatchProgress& progress);
} // 命名空间 sceneforge::media
