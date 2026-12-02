#pragma once
#include <QString>

namespace sceneforge::platform {
// 已打开的文件句柄可能继续有效；保存前用新句柄复核当前目录写权限。
bool probeDirectoryWrite(const QString& directory, QString* error);
}
