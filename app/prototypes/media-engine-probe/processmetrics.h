#pragma once

#include <QJsonObject>

namespace sceneforge::probe {
// 只读当前 Windows 进程资源与实际模块路径，供独立引擎验证使用。
QJsonObject processMetrics(bool includeModules);
}
