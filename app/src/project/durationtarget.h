#pragma once

#include <QString>
#include <optional>

namespace sceneforge::project {

struct DurationTarget {
    double minimumSeconds = 0;
    double maximumSeconds = 0;
};

// 剧本与分镜共用目标时长规则；先校验浮点范围，不对小数秒取整。
std::optional<DurationTarget> parseDurationTarget(const QString& text);

} // 命名空间 sceneforge::project
