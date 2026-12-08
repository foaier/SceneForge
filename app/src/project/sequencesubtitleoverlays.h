#pragma once
#include "../media/sequencesubtitleoverlay.h"

namespace sceneforge::project {
struct ProjectDraft;
struct EditSequenceDraft;
// 只封存映射仍有效且可见的字幕；过期原因继续由字幕选择报告呈现。
bool collectSequenceSubtitleOverlays(const ProjectDraft& draft, const EditSequenceDraft& sequence,
    QList<media::SequenceSubtitleOverlay>* output, QString* error);
}
