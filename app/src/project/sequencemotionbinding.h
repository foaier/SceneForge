#pragma once
#include "editsequence.h"
namespace sceneforge::project {
QString sequenceMotionInputDigest(const EditSequenceDraft& sequence, const QString& clipId,
    const QString& effectId, const QList<SequenceVideoEffect>& effects);
bool validateSequenceMotionBindings(const EditSequenceDraft& sequence, QString* error);
}
