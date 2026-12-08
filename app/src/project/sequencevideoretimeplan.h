#pragma once

#include "editsequence.h"

namespace sceneforge::project {
struct SequenceVideoRetimeRequest {
    QString clipId;
    qint64 sourceIn = 0, sourceOut = 0;
    media::PlaybackSpeed speed;
    bool reverse = false;
    qint64 freezeFrame = -1, freezeDuration = 0;
};
struct SequenceVideoRetimePlan {
    EditSequenceDraft sequence;
    QStringList notices;
};
bool planSequenceVideoRetime(const EditSequenceDraft& sequence, const SequenceVideoRetimeRequest& request,
                           SequenceVideoRetimePlan* output, QString* error);
} // 命名空间 sceneforge::project
