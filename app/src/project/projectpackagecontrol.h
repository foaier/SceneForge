#pragma once

#include <QString>
#include <functional>

namespace sceneforge::project {

// 回调只在执行打包或恢复的线程调用；取消与进入发布阶段须由调用方协调。
struct ProjectPackageControl final {
    std::function<bool()> cancelled;
    std::function<bool()> beginPublish;
    std::function<void(const QString& phase, int percent)> progress;
};

} // 命名空间 sceneforge::project
