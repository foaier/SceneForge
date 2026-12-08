#pragma once

#include "sequencemltvideosource.h"
#include "../project/sequencevideotransitionplan.h"

namespace sceneforge::media {

// 在已合成的下层画面上绘制一个视频轨；只在整轨成功后更新画布。
bool renderSequenceVideoTrack(const SequenceRenderSnapshot& snapshot, SequenceVideoSourcePool* pool,
    const project::SequenceVideoTrack& track, const QList<project::ResolvedVideoTransition>& transitions,
    qint64 position, const std::atomic_bool& cancelled, QImage* canvas, QString* error);

} // 命名空间 sceneforge::media
