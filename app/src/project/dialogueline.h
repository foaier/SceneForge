#pragma once
#include "dialogueaudio.h"

#include <QHash>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace sceneforge::project {
struct ProjectDraft;

// 一条表演用台词及其来源快照。来源失效时保留旧身份和正文，不按名称重新匹配。
struct DialogueLineDraft {
    QString id;
    QString episodeId;
    QString sourceBlockId;
    QString sourceVersionId;
    QString sourceText;
    QString sourceLanguage;
    QString sourceBlockType;
    QString sceneId;
    QString originalLineId;
    QString originalText;
    QString language;
    QString text;
    // 翻译候选经明确接受后才成为当前译稿；原始对白使用 not_applicable。
    QString translationStatus = QStringLiteral("not_applicable");
    QVariantMap translationSettings;
    QString speakerKind = QStringLiteral("unassigned");
    QString characterId;
    QVariantMap delivery;
    QList<DialogueAudioDraft> audioCandidates;
    QVariantMap speechPlan;
    bool operator==(const DialogueLineDraft&) const = default;
};

QStringList dialogueDeliveryKeys();
bool validateDialogueDelivery(const QVariantMap& delivery, QString* error);
bool validateTranslationSettings(const QVariantMap& settings, QString* error);
QVariantMap dialogueLineMap(const DialogueLineDraft& line);
bool decodeDialogueLine(const QVariantMap& value, DialogueLineDraft* line, QString* error);
const DialogueLineDraft* findDialogueLine(const ProjectDraft& draft, const QString& id);
QVariantMap dialogueSource(const ProjectDraft& draft, const DialogueLineDraft& line);
QVariantMap dialogueLineView(const ProjectDraft& draft, const DialogueLineDraft& line);
bool validateDialogueLines(const ProjectDraft& draft, QString* error);
QHash<QString, QString> copyEpisodeDialogueLines(ProjectDraft* draft, const QString& sourceId, const QString& targetId,
                              const QHash<QString, QString>& blockIds, const QHash<QString, QString>& sceneIds,
                              const QHash<QString, QString>& versionIds, const QHash<QString, QString>& versionBlockIds,
                              const QHash<QString, QString>& shotIds, QHash<QString, QString>* candidateIds = nullptr);
} // 命名空间 sceneforge::project
