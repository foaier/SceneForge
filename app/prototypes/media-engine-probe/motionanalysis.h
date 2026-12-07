#pragma once

#include <Mlt.h>
#include <QJsonObject>
#include <QString>
#include <memory>

namespace sceneforge::probe {

// 分析阶段与随机定位渲染分离，避免有状态算法在任意定位时复用错误历史。
void analyzeMotion(Mlt::Profile &settings, const QString &directory, const QString &kind,
                   const QString &destination);
std::unique_ptr<Mlt::Producer> analyzedMotionGraph(Mlt::Profile &settings,
    const QString &directory, const QString &scenario);

} // 命名空间 sceneforge::probe
