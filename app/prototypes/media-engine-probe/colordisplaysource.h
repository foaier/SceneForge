#pragma once

#include <Mlt.h>
#include <QString>
#include <memory>

namespace sceneforge::probe {

struct ColorSourceStatus {
    QString error;
    int convertedFrames = 0;
};

// 领域外的原型 producer：在合成前转换到统一显示空间，失败不得悄悄返回测试图。
std::unique_ptr<Mlt::Producer> colorDisplaySource(Mlt::Profile &outputProfile, const QString &path,
                                                const std::shared_ptr<ColorSourceStatus> &status);

} // 命名空间 sceneforge::probe
