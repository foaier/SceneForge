#pragma once

#include <QByteArray>
#include <QString>

namespace sceneforge::media {
// 表示经过校验的 RIFF/WAVE 采样布局；浮点/有效位深分别记录，不能仅靠容器位深猜测。
struct WaveAudioInfo {
    int channels = 0;
    int sampleRate = 0;
    int bitsPerSample = 0;
    int frameBytes = 0;
    qint64 frameCount = 0;
    qint64 dataOffset = 0;
    qint64 dataBytes = 0;
    bool floatingPoint = false;
    int validBitsPerSample = 0; // 零表示与容器位深相同；扩展 PCM 可使用左对齐的较低有效位深。
    qint64 durationMilliseconds() const;
    bool operator==(const WaveAudioInfo&) const = default;
};

// 普通导入保持 512 MiB；派生缓存可明确申请至 1 GiB，仍只分块读取。
inline constexpr qint64 defaultWaveFileLimit = 512LL * 1024 * 1024;
inline constexpr qint64 maximumWaveFileLimit = 1024LL * 1024 * 1024;
bool probeWaveAudio(const QString& path, WaveAudioInfo* result, QString* error,
                    qint64 maximumFileBytes = defaultWaveFileLimit);
// 片段用整数采样帧表示；只读原件，单次最多读取 32 MiB PCM。
bool readWaveAudioFrames(const QString& path, const WaveAudioInfo& expected,
                         qint64 firstFrame, qint64 endFrame, QByteArray* pcm, QString* error,
                         qint64 maximumFileBytes = defaultWaveFileLimit);
} // 命名空间 sceneforge::media
