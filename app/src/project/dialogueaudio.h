#pragma once
#include "audioclip.h"
#include "dialoguemixsettings.h"
#include <QVariantMap>

namespace sceneforge::project {
struct ProjectDraft;
struct DialogueLineDraft;
struct DialogueAudioDraft : AudioClipDraft {
    QString shotId;
    QVariantMap inputSnapshot;
    qint64 placementMilliseconds = 0;
    bool positionUnresolved = false;
    QVariantMap mediaLink;
    QVariantMap generation;
    DialogueMixSettings mixSettings;
    bool operator==(const DialogueAudioDraft&) const = default;
};
QVariantMap dialogueAudioInput(const ProjectDraft& draft, const DialogueLineDraft& line);
QVariantMap dialogueAudioMap(const DialogueAudioDraft& audio);
bool decodeDialogueAudio(const QVariantMap& value, DialogueAudioDraft* audio, QString* error);
bool validateDialogueAudio(const ProjectDraft& draft, QString* error);
QVariantMap dialogueAudioView(const ProjectDraft& draft, const DialogueLineDraft& line, const DialogueAudioDraft& audio);
} // 命名空间 sceneforge::project
