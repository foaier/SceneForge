#pragma once
#include "soundcue.h"
#include <QSqlDatabase>

namespace sceneforge::project {
bool createSoundCueTable(const QSqlDatabase& database, QString* error);
bool loadSoundCues(const QSqlDatabase& database, QList<SoundCueDraft>* cues, QString* error);
bool saveSoundCues(const QSqlDatabase& database, const QList<SoundCueDraft>& cues, QString* error);
bool migrateAudioPositions(const QSqlDatabase& database, QString* error);
bool sanitizeSoundCuesForPackage(const QSqlDatabase& database, QString* error);
}
