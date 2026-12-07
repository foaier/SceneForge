#pragma once
#include "dialoguemediacheckjob.h"
#include "previewframemailbox.h"
#include <functional>

namespace sceneforge::media {
struct DialoguePreviewResult {
    bool success = false, cancelled = false;
    QString error;
    QVariantMap report;
};
DialoguePreviewResult playDialoguePreview(const DialogueMediaCheckInput& input, const QVariantMap& cue,
    const std::atomic_bool& cancelled, PreviewFrameMailbox* frames,
    const std::function<void(const QString&)>& phaseChanged, const QVariantMap& formalSubtitle = {});
}
