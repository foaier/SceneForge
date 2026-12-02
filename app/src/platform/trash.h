#pragma once

#include <QString>
#include <functional>

namespace sceneforge::platform {

// 调用方负责范围核对与互斥；测试可替换系统操作以验证失败和不可取消阶段。
using TrashOperation = std::function<bool(const QString& path, QString* error)>;
bool moveToTrash(const QString& path, QString* error);

} // 命名空间 sceneforge::platform
