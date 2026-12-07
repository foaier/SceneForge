#pragma once

#include "deviceplaybackgraph.h"
#include "proxycatalog.h"

namespace sceneforge::probe {

// 四路独立真实文件经 affine 合成；每个来源均有自身的镜头裁剪、空白与循环。
class QuadProbeVideo final {
public:
    explicit QuadProbeVideo(const PlaybackLayout &layout, const std::atomic_bool* cancelled = nullptr);
    QByteArray rgbaFrame(int frame);
private:
    PlaybackLayout layout_;
    ProxyMediaSnapshot media_;
    Mlt::Profile settings_;
    Mlt::Tractor graph_;
};

} // 命名空间 sceneforge::probe
