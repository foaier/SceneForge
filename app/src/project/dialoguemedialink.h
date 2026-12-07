#pragma once
#include <QVariantMap>
#include <QSet>

namespace sceneforge::project {
struct ProjectDraft;
struct DialogueLineDraft;
struct DialogueAudioDraft;
// 保存用户明确选择的媒体身份和字幕段快照，不以字幕序号或相似文本自动重建关联。
QVariantMap dialogueMediaLinkInput(const ProjectDraft& draft, const DialogueLineDraft& line, const DialogueAudioDraft& audio);
bool validateDialogueMediaLink(const QVariantMap& link, QString* error);
QVariantMap dialogueMediaLinkState(const ProjectDraft& draft, const DialogueLineDraft& line,
                                  const DialogueAudioDraft& audio, const QSet<QString>& unavailableAssets = {});
} // 命名空间 sceneforge::project
