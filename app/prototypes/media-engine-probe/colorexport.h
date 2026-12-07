#pragma once

#include <string>

namespace sceneforge::probe {

// 仅验证同一色彩解释下的十位裁剪输出，不进行色调映射或改变输入声明。
void runColorExport(const std::string &scenario, const std::string &destination);

} // 命名空间 sceneforge::probe
