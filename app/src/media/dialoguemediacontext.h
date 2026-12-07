#pragma once
#include "dialoguemediacheckjob.h"

namespace sceneforge::project { class ProjectController; }
namespace sceneforge::media {
QVariantMap dialogueMediaContext(const project::ProjectController& projects,
                                const QString& lineId, const QString& candidateId);
// 文件可用性由后台逐项核验，不混入批次登记快照的失效判断。
QVariantMap dialogueMediaIdentity(QVariantMap context);
bool prepareDialogueMediaCheck(const QVariantMap& context, const QString& videoId,
                              const QString& subtitleId, bool subtitleScopeConfirmed,
                              DialogueMediaCheckInput* input, QString* error);
} // 命名空间 sceneforge::media
