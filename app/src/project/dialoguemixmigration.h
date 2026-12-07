#pragma once
#include <QSqlDatabase>

namespace sceneforge::project {
bool validateNoPrematureDialogueMix(const QSqlDatabase& database, QString* error);
bool validatePreDialogueMix(const QSqlDatabase& database, QString* error);
bool validateStoredDialogueAudio(const QSqlDatabase& database, QString* error);
}
