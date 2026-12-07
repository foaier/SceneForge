#pragma once
#include "voiceauthorization.h"
#include <QSqlDatabase>
namespace sceneforge::project {
bool createVoiceAuthorizationTable(const QSqlDatabase& db, QString* error);
bool loadVoiceAuthorizations(const QSqlDatabase& db, QList<VoiceAuthorizationDraft>* records, QString* error);
bool saveVoiceAuthorizations(const QSqlDatabase& db, const QList<VoiceAuthorizationDraft>& records, QString* error);
}
