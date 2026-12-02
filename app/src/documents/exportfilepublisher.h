#pragma once

#include <QString>

namespace sceneforge::documents {

// 先写同目录临时文件，再发布完整输出；已有文件始终拒绝覆盖。
bool publishExportFile(const QString& source, const QString& destination, QString* error);

} // 命名空间 sceneforge::documents
