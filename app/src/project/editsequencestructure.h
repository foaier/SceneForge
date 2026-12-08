#pragma once
#include <QHash>
#include <QString>

namespace sceneforge::project {
struct ProjectDraft;
void copyEpisodeEditSequences(ProjectDraft* draft, const QString& sourceEpisode, const QString& targetEpisode,
    const QHash<QString, QString>& shots, const QHash<QString, QString>& lines,
    const QHash<QString, QString>& cues, const QHash<QString, QString>& candidates, const QHash<QString, QString>& subtitles = {},
    const QHash<QString, QString>& scenes = {}, const QHash<QString, QString>& references = {});
void relocateEpisodeEditSequences(ProjectDraft* draft, const QString& sourceEpisode, const QString& targetEpisode);
}
