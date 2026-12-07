#pragma once

#include <QString>
#include <atomic>
#include <functional>

namespace sceneforge::probe {

// 独立引擎原型：顺序解码到私有浮点 WAV，再由准确的采样边界随机读取。
// 返回实际解码采样数；失败/取消抛出异常，不发布部分结果或覆盖旧文件。
qint64 decodeCompressedAudio(const QString &source, const QString &destination,
                             const std::atomic_bool &cancelled,
                             const std::function<void(qint64)> &progress = {});

} // 命名空间 sceneforge::probe
