#pragma once
#include <QVariantMap>

namespace sceneforge::project { class ProjectController; }
namespace sceneforge::media {
// 正式字幕的预览范围来自当前作品，界面只传稳定身份，不自行拼接录音或时间。
QVariantMap subtitlePreviewContext(const project::ProjectController& projects,
                                  const QString& trackId, const QString& segmentId);
QString subtitleMediaScopeError(const QVariantMap& track, const QVariantMap& context);
}
