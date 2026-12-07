#pragma once
#include "rationalwaveproducer.h"

namespace sceneforge::probe {

// 导出原型的两路真实 PCM：首路一秒，次路延后三帧；每个周期末保留静音。
class ExportAudio final {
public:
    ExportAudio(Mlt::Profile &settings, Mlt::Tractor &graph, int repeats,
                const QString &unavailablePath = {});
    void verifySources() const;
    bool failed() const;
    int dialogueFramesRead() const;

private:
    std::shared_ptr<RationalWaveSource> dialogue_;
    std::shared_ptr<RationalWaveSource> music_;
    Mlt::Playlist dialogueTrack_;
    Mlt::Playlist musicTrack_;
};

} // 命名空间 sceneforge::probe
