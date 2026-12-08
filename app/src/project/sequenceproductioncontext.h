#pragma once
#include "projectdraft.h"
#include "sequenceproductionrecord.h"

namespace sceneforge::project {
QVariantMap sequenceProductionTarget(const ProjectDraft& draft, const QString& episodeId,
    const QString& kind, const QString& targetId);
QVariantList sequenceProductionTargets(const ProjectDraft& draft, const EditSequenceDraft& sequence);
QVariantList sequenceProductionMaterials(const ProjectDraft& draft);
QString sequenceProductionMaterialKey(const SequenceReplacementMaterial& material);
QString sequenceProductionTimelineDigest(const EditSequenceDraft& sequence);
QString sequenceProductionBasis(const ProjectDraft& draft, const EditSequenceDraft& sequence,
    const QString& episodeId, const QString& kind, const QString& targetId, const QString& timelineDigest = {});
} // 命名空间 sceneforge::project
