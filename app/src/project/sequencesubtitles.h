#pragma once
#include "editsequence.h"
#include <QVariantMap>

namespace sceneforge::project {
struct ProjectDraft;
QString sequenceTimelineDigest(const EditSequenceDraft& sequence);
QVariantList sequenceSubtitleChoices(const ProjectDraft& draft, const EditSequenceDraft& sequence);
QVariantMap sequenceSubtitleSelection(const ProjectDraft& draft, const EditSequenceDraft& sequence, qint64 firstSample, qint64 endSample);
QVariantList activeSequenceSubtitles(const QVariantMap& selection, qint64 positionTicks);
bool setSequenceSubtitleBinding(const ProjectDraft& draft, EditSequenceDraft* sequence, const QString& linkId,
    const QString& trackId, qint64 sourceIn, qint64 sourceOut, qint64 startSample, QString* error);
} // 命名空间 sceneforge::project
