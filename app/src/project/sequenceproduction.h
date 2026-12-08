#pragma once
#include "sequenceproductioncontext.h"

namespace sceneforge::project {
QVariantMap sequenceProductionReport(const ProjectDraft& draft, const EditSequenceDraft& sequence);
bool planSequenceProduction(const ProjectDraft& draft, const EditSequenceDraft& sequence, const QString& recordId,
    const QVariantMap& values, EditSequenceDraft* output, QStringList* notices, QString* error);
} // 命名空间 sceneforge::project
