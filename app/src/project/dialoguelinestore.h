#pragma once
#include "dialogueline.h"
#include <QSqlDatabase>

namespace sceneforge::project {
bool migrateDialogueMediaLinks(const QSqlDatabase& database, QString* error);
bool createDialogueLineTable(const QSqlDatabase& database, QString* error);
bool loadDialogueLines(const QSqlDatabase& database, QList<DialogueLineDraft>* lines, QString* error);
bool saveDialogueLines(const QSqlDatabase& database, const QList<DialogueLineDraft>& lines, QString* error);
bool sanitizeDialogueAudioForPackage(const QSqlDatabase& database, bool includeBible, bool includeStoryboard, QString* error);
} // 命名空间 sceneforge::project
