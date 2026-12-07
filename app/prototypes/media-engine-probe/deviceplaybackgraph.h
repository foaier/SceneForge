#pragma once

#include "rationalwaveproducer.h"

namespace sceneforge::probe {
class ProxyCatalog;

enum class VideoSourceSet { Single, QuadOriginal, QuadProxy };

// 仅用于设备链路原型：两个有实际裁剪点的镜头，中间保留三帧空白。
struct PlaybackLayout {
    explicit PlaybackLayout(int numerator, int repeatCount = 1, VideoSourceSet sources = VideoSourceSet::Single)
        : rate(numerator), repeats(repeatCount), sourceSet(sources) {
        require((rate == 24000 || rate == 30000 || rate == 60000) && repeats >= 1 && repeats <= 100,
                "playback fixture layout outside supported bounds");
        // 先限定输入，再计算长度，避免非法重复次数在验证前发生整数溢出。
        firstEnd = rate / 1001;
        secondStart = firstEnd + 3;
        cycleEnd = secondStart + firstEnd + 7;
        end = cycleEnd * repeats;
    }
    int rate;
    int firstEnd = 0;
    int secondStart = 0;
    int cycleEnd = 0;
    int repeats;
    int end = 0;
    VideoSourceSet sourceSet;
    std::shared_ptr<const ProxyCatalog> proxyCatalog;
};

class DeviceProbeAudio {
public:
    DeviceProbeAudio(const PlaybackLayout &layout, int startFrame);
    qint64 read(char *destination, qint64 bytes);
    const QString &error() const noexcept { return error_; }
    qint64 maximumPendingBytes() const noexcept { return maximumPending_; }
    // 注入来源读取失败，不删除/修改真实样例；用于验证失败不能退化成成功的静音。
    void failAtFrame(int frame) noexcept { failureFrame_ = frame; }

private:
    Mlt::Profile settings_;
    FrameSampleClock clock_;
    std::shared_ptr<RationalWaveSource> dialogue_;
    std::shared_ptr<RationalWaveSource> music_;
    Mlt::Playlist dialogueTrack_;
    Mlt::Playlist musicTrack_;
    Mlt::Tractor graph_;
    int nextFrame_;
    int endFrame_;
    int failureFrame_ = -1;
    QByteArray pending_;
    qint64 pendingOffset_ = 0;
    qint64 maximumPending_ = 0;
    QString error_;
};

class DeviceProbeVideo {
public:
    explicit DeviceProbeVideo(const PlaybackLayout &layout);
    void verifyFrame(int frame);
    QByteArray rgbaFrame(int frame);

private:
    PlaybackLayout layout_;
    Mlt::Profile settings_;
    Mlt::Playlist sequence_;
    Mlt::Tractor graph_;
};

void checkDevicePlayback();

} // 命名空间 sceneforge::probe
