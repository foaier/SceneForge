#pragma once
#include "projectdraft.h"
#include <QSet>

namespace sceneforge::project {
// 仅根据当前对白及音频元数据检查，不把计划时长或人工听感推断为实测结果。
QVariantMap reviewDialogueAudio(const ProjectDraft& draft, const QString& episodeId,
                               const QString& language, const QSet<QString>& unavailableAssets);
}
