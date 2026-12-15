#pragma once
#include <QHash>
#include <QList>
#include <QVariantMap>

namespace sceneforge::project {
struct ProjectDraft;
// 字幕段身份保持稳定；正文和时间修改生成新修订，确认只针对明确的修订和对白快照。
struct SubtitleSegmentDraft {
    QString id, revisionId, text, dialogueId, candidateId, confirmedRevisionId;
    QString speakerLabel, sourceCueIdentifier;
    QString kind = QStringLiteral("dialogue");
    qint64 startMilliseconds = 0, endMilliseconds = 0;
    QVariantMap sourceSnapshot;
};
// 一轨使用一种语言和同一个镜头零点。无镜头时使用本集零点，不能自动互相换算。
struct SubtitleTrackDraft {
    QString id, episodeId, language, shotId, revisionId;
    bool positionUnresolved = false;
    QList<SubtitleSegmentDraft> segments;
};
QVariantMap subtitleSegmentMap(const SubtitleSegmentDraft& segment);
QVariantMap subtitleTrackMap(const SubtitleTrackDraft& track);
bool decodeSubtitleTrack(const QVariantMap& value, SubtitleTrackDraft* track, QString* error);
bool validateSubtitleTracks(const ProjectDraft& draft, QString* error);
QVariantMap subtitleSegmentView(const ProjectDraft& draft, const SubtitleTrackDraft& track, const SubtitleSegmentDraft& segment);
QVariantMap subtitleTrackView(const ProjectDraft& draft, const SubtitleTrackDraft& track);
QVariantMap currentSubtitleSource(const ProjectDraft& draft, const SubtitleTrackDraft& track, const SubtitleSegmentDraft& segment);
QHash<QString, QString> copyEpisodeSubtitles(ProjectDraft* draft, const QString& sourceId, const QString& targetId,
                         const QHash<QString, QString>& lines, const QHash<QString, QString>& shots);
void relocateSubtitleTracks(ProjectDraft* draft, const QString& sourceEpisode, const QString& targetEpisode, bool merge);
} // 命名空间 sceneforge::project
