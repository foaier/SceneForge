#pragma once
#include "pcmsignalanalysis.h"
#include "sequencerendersnapshot.h"

namespace sceneforge::media {
// Compare role-separated PCM after gains/automation/ducking, before track
// processors. This is a level-risk cue, not a speech-intelligibility verdict.
SignalAnalysisResult analyzeSequenceDialogueBalance(const SequenceRenderSnapshot& snapshot,
    qint64 firstSample, qint64 endSample, const std::atomic_bool& cancelled);
}
