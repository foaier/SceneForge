#pragma once
#include "audioclip.h"
#include <QList>
#include <QHash>

namespace sceneforge::project {
struct ProjectDraft;
struct SoundCandidateDraft : AudioClipDraft {
    QVariantMap directionSnapshot;
};
// 一个声音条目对应音乐、环境声或音效；候选独立，编排与混音参数按条目保存。
struct SoundCueDraft {
    QString id, episodeId, sceneId, shotId;
    QString category = QStringLiteral("music");
    QString title, language;
    QVariantMap directions;
    qint64 startMilliseconds = 0;
    double gain = 1;
    bool muted = false;
    bool duckForDialogue = true;
    bool positionUnresolved = false;
    QList<SoundCandidateDraft> candidates;
};
QStringList soundDirectionKeys();
QVariantMap soundDirectionSnapshot(const SoundCueDraft& cue);
QVariantMap soundCandidateMap(const SoundCandidateDraft& candidate);
QVariantMap soundCueMap(const SoundCueDraft& cue);
bool decodeSoundCue(const QVariantMap& value, SoundCueDraft* cue, QString* error);
bool validateSoundCues(const ProjectDraft& draft, QString* error);
QVariantMap soundCueView(const ProjectDraft& draft, const SoundCueDraft& cue);
const SoundCueDraft* findSoundCue(const ProjectDraft& draft, const QString& id);
void copyEpisodeSoundCues(ProjectDraft* draft, const QString& sourceId, const QString& targetId,
                         const QHash<QString, QString>& scenes, const QHash<QString, QString>& shots,
                         QHash<QString, QString>* cueIds = nullptr, QHash<QString, QString>* candidateIds = nullptr);
}
