#pragma once
#include "sequencerendersnapshot.h"
#include <QRect>

namespace sceneforge::media {
struct SequenceMulticamView {
    QString groupId, name, audioId, outputTrackId;
    QStringList cameraIds;
    qint64 firstFrame = 0, endFrame = 0;
    int columns = 0, rows = 0;
};
// 最后一格为当前选段输出；其余格按已保存的机位顺序排列。
bool resolveSequenceMulticamView(const project::EditSequenceDraft& sequence, const QString& groupId,
    SequenceMulticamView* output, QString* error);
QRect sequenceMulticamTile(const SequenceMulticamView& view, QSize displaySize, int index);
bool validSequenceMulticamDisplay(const project::EditSequenceDraft& sequence, const SequenceMulticamView& view, QSize displaySize);
// 仅改变工作副本的试听开关，保留参考片段的裁点、音量和原件身份。
bool isolateSequenceMulticamAudio(SequenceRenderSnapshot* snapshot, const QString& groupId,
    qint64 firstSample, qint64 endSample, QString* error);
} // 命名空间 sceneforge::media
