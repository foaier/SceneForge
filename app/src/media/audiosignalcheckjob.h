#pragma once
#include "pcmsignalanalysis.h"
#include "../project/audioclip.h"

namespace sceneforge::media {
SignalAnalysisResult checkAudioSignal(const QString& root, const QVariantMap& asset,
    const project::AudioClipDraft& clip, const std::atomic_bool& cancelled,
    const std::function<void(int)>& progress = {});
}
