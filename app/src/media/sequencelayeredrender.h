#pragma once
#include "sequencepicture.h"
#include "sequencemltvideosource.h"
#include "../project/sequencevideotransitionplan.h"

namespace sceneforge::media {
bool renderSequenceVideoLayers(const SequenceRenderSnapshot& snapshot, SequenceVideoSourcePool* pool, QSize size,
    qint64 position, const std::atomic_bool& cancelled, SequenceVideoFrame* output, QString* error,
    const QList<project::ResolvedVideoTransition>& transitions = {});
} // 命名空间 sceneforge::media
