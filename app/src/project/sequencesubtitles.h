#pragma once
#include "editsequence.h"
#include <QVariantMap>

namespace sceneforge::project {
struct ProjectDraft;
struct SubtitleTrackDraft;
bool sequenceSubtitleOriginMatches(const EditSequenceDraft& sequence, const SequenceSubtitleBinding& binding, const SubtitleTrackDraft& track);
QString sequenceTimelineDigest(const EditSequenceDraft& sequence);
QVariantList sequenceSubtitleChoices(const ProjectDraft& draft, const EditSequenceDraft& sequence);
// 手工关联和内容复用共用规模校验，超限时保留原编辑结果。
bool validateSequenceSubtitleWorkload(const ProjectDraft& draft, const EditSequenceDraft& sequence, QString* error);
QVariantMap sequenceSubtitleSelection(const ProjectDraft& draft, const EditSequenceDraft& sequence, qint64 firstSample, qint64 endSample);
QVariantList activeSequenceSubtitles(const QVariantMap& selection, qint64 positionTicks);
bool setSequenceSubtitlePresentation(EditSequenceDraft* sequence, const QString& bindingId,
    bool visible, int direction, QString* error);
bool setSequenceSubtitleBinding(const ProjectDraft& draft, EditSequenceDraft* sequence, const QString& linkId,
    const QString& trackId, qint64 sourceIn, qint64 sourceOut, qint64 startSample, QString* error);
} // 命名空间 sceneforge::project
