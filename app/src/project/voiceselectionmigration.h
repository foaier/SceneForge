#pragma once
#include <QSqlDatabase>

namespace sceneforge::project {
bool validatePreVoiceSelection(const QSqlDatabase& database, QString* error);
bool validatePreSpeechPlan(const QSqlDatabase& database, QString* error);
}
