#pragma once
#include "editsequence.h"
#include <QSqlDatabase>
#include <QStringList>

namespace sceneforge::project {
struct ProjectDraft;
bool validateProjectEditSequences(const ProjectDraft& project, QString* error);
bool createEditSequenceTable(const QSqlDatabase& database, QString* error);
bool migrateSequenceSubtitleBindings(const QSqlDatabase& database, QString* error);
bool validatePreSequenceFormat(const QSqlDatabase& database, QString* error);
bool validatePreSequenceTiming(const QSqlDatabase& database, QString* error);
bool validatePreSequenceAnnotations(const QSqlDatabase& database, QString* error);
bool validatePreSequenceGroups(const QSqlDatabase& database, QString* error);
bool validatePreSubtitlePresentation(const QSqlDatabase& database, QString* error);
bool validatePreSubtitleOrigin(const QSqlDatabase& database, QString* error);
bool validatePreSequenceGraphics(const QSqlDatabase& database, QString* error);
bool validatePreSequenceImages(const QSqlDatabase& database, QString* error);
bool validatePreSequenceLocks(const QSqlDatabase& database, QString* error);
bool validatePreSequenceWindows(const QSqlDatabase& database, QString* error);
bool validatePreSequenceHandles(const QSqlDatabase& database, QString* error);
bool validatePreSequenceSynchronization(const QSqlDatabase& database, QString* error);
bool validatePreSequenceProduction(const QSqlDatabase& database, QString* error);
bool validatePreSequenceMulticam(const QSqlDatabase& database, QString* error);
bool validatePreSequenceVideoEffects(const QSqlDatabase& database, QString* error);
bool validatePreSequenceVideoRetime(const QSqlDatabase& database, QString* error);
bool validatePreSequenceVideoTransitions(const QSqlDatabase& database, QString* error);
bool validatePreSequenceColorGrade(const QSqlDatabase& database, QString* error);
bool validatePreSequenceVideoMask(const QSqlDatabase& database, QString* error);
bool validatePreSequenceChromaKey(const QSqlDatabase& database, QString* error);
bool validatePreSequenceImageFilters(const QSqlDatabase& database, QString* error);
bool validatePreSequenceMotion(const QSqlDatabase& database, QString* error);
bool validatePreGraphicAnimation(const QSqlDatabase& database, QString* error);
bool validatePreSequenceSubtitleStyle(const QSqlDatabase& database, QString* error);
bool validatePreSequenceAudioAutomation(const QSqlDatabase& database, QString* error);
bool loadEditSequences(const QSqlDatabase& database, QList<EditSequenceDraft>* sequences, QString* error);
// 由作品仓库的外层事务负责提交/回滚，与其他作品数据原子保存。
bool saveEditSequences(const QSqlDatabase& database, const QList<EditSequenceDraft>& sequences, QString* error);
bool sanitizeEditSequencesForPackage(const QSqlDatabase& database, bool story, bool storyboard,
    bool versions, QString* error, bool visualReferences = true,
    bool restrictLanguages = false, const QStringList& languages = {});
}
