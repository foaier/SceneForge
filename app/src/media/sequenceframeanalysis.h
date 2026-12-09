#pragma once
#include <QByteArray>
#include <QSize>
#include <QVariantMap>
#include <atomic>
#include <functional>
#include "sequencemediaprobe.h"
#include "../project/editsequence.h"
#include "sequencesubtitleoverlay.h"

namespace sceneforge::media {
struct SequenceFrameAnalysisResult {
    bool success = false;
    QString error;
    QVariantMap report;
};
// Performs bounded checks on the exact scaled preview frames, never on source files or saved edits.
SequenceFrameAnalysisResult analyzeSequencePreviewFrames(qint64 firstFrame, qint64 endFrame, QSize size,
    const std::function<bool(qint64, QByteArray*, QString*)>& readRgba64,
    const std::atomic_bool& cancelled);
// Adds timeline-context risks that cannot be inferred from pixels alone. Findings are review prompts, not defect verdicts.
QVariantMap analyzeSequencePreviewContext(const project::EditSequenceDraft& sequence,
    const QList<SequenceDecodedSource>& sources, const QList<SequenceSubtitleOverlay>& subtitles,
    qint64 firstFrame, qint64 endFrame);
}
