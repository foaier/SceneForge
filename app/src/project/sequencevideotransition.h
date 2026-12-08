#pragma once

#include "../media/frameboundary.h"
#include <QList>
#include <QSet>
#include <QString>

namespace sceneforge::project {

// 时长保存为精确时间，切点跟随片段；不以变更素材裁点来伪造片段之间的转场。
struct SequenceVideoTransition {
    QString id, name, kind;
    bool enabled = true;
    QString leftClipId, rightClipId;
    media::FrameBoundary before{0, 1}, after{0, 1};
    bool operator==(const SequenceVideoTransition&) const = default;
};

bool validSequenceTransitionKind(const QString& kind);
bool validateSequenceTransitionMetadata(const SequenceVideoTransition& value, QString* error);
bool validateSequenceVideoTransitions(const QList<SequenceVideoTransition>& values, QSet<QString>* identities, QString* error);

} // 命名空间 sceneforge::project
