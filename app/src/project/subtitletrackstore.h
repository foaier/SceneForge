#pragma once
#include "subtitletrack.h"
#include <QSqlDatabase>

namespace sceneforge::project {
bool createSubtitleTrackTable(const QSqlDatabase& database, QString* error);
bool loadSubtitleTracks(const QSqlDatabase& database, QList<SubtitleTrackDraft>* tracks, QString* error);
bool saveSubtitleTracks(const QSqlDatabase& database, const QList<SubtitleTrackDraft>& tracks, QString* error);
bool sanitizeSubtitlesForPackage(const QSqlDatabase& database, bool story, bool bible, bool storyboard, bool versions, QString* error);
}
