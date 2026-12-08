#pragma once

#include "sequencetransitionwindow.h"

namespace sceneforge::project {

struct ResolvedVideoTransition {
    SequenceVideoTransition value;
    SequenceTransitionWindow window;
};
struct SequenceVideoTransitionPlan {
    EditSequenceDraft sequence;
    QStringList notices;
};

bool resolveSequenceActiveTransitions(const EditSequenceDraft& sequence,
    QList<ResolvedVideoTransition>* output, QString* error);
bool planSequenceVideoTransitions(const EditSequenceDraft& sequence, const QList<SequenceVideoTransition>& values,
    SequenceVideoTransitionPlan* output, QString* error);

} // 命名空间 sceneforge::project
