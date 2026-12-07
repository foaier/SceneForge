#pragma once

#include "framesampleclock.h"
#include "probechecks.h"

#include "../../src/media/waveaudio.h"
#include <atomic>
#include <utility>

namespace sceneforge::probe {

struct RationalWaveSource {
    RationalWaveSource(QString file, const FrameSampleClock &time, int start)
        : path(std::move(file)), clock(time), timelineStart(start) {}
    QString path;
    media::WaveAudioInfo format;
    FrameSampleClock clock;
    int timelineStart = 0;
    qint64 sourceSampleIn = 0;
    std::atomic_bool cancelled = false;
    std::atomic_bool failed = false;
    std::atomic_int framesRead = 0;
    // 仅用于原型验证一次真实打开失败，不删除或修改任何原始文件。
    int unavailableFrame = -1;
    QString unavailablePath;
    QString error;
};

// 独立原型边界：只读已验证的 PCM，按序列绝对帧计算声音区间；不更改上游解码器。
std::unique_ptr<Mlt::Producer> rationalWaveProducer(Mlt::Profile &profile,
                                                  const std::shared_ptr<RationalWaveSource> &source);
void checkRationalWaveGraph();

} // 命名空间 sceneforge::probe
