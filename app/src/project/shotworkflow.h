#pragma once

#include <QString>
#include <QVariantList>

namespace sceneforge::project {

// 镜头制作进度是人工标记，与正文确认及服务任务状态独立。
bool isShotWorkflowStatus(const QString& status);
QVariantList shotWorkflowChoices();

} // 命名空间 sceneforge::project
