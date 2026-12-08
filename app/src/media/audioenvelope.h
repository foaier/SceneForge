#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace sceneforge::media {

enum class AudioEnvelopeInterpolation { Linear, Hold, Smooth };

struct AudioEnvelopeKey {
    std::int64_t sample = 0;
    double value = 0;
    AudioEnvelopeInterpolation interpolation = AudioEnvelopeInterpolation::Linear;
    bool operator==(const AudioEnvelopeKey&) const = default;
};

struct AudioEnvelopeCurve {
    double value = 0;
    std::vector<AudioEnvelopeKey> keys;
    bool operator==(const AudioEnvelopeCurve&) const = default;
};

struct AudioFadeRange {
    std::int64_t firstSample = 0, endSample = 0;
    bool operator==(const AudioFadeRange&) const = default;
};

// 使用内容的 48 kHz 采样坐标；裁去的时间由 offsetSamples 保留，移动不重置包络。
// 左右平衡保留居中时的两个原声道，仅衰减远侧声道，不把立体声混为单声道。
struct AudioEnvelope {
    bool enabled = true;
    std::int64_t offsetSamples = 0;
    AudioEnvelopeCurve gainDb, balance;
    std::optional<AudioFadeRange> fadeIn, fadeOut;
    bool operator==(const AudioEnvelope&) const = default;
};

bool validateAudioEnvelope(const AudioEnvelope& envelope, std::string* error);

// 只计算增益，不改写或限幅音频。按绝对内容采样求值，任意分块和跳读的结果一致。
// 每次最多一秒；失败或取消时接收对象保持不变，关闭效果仍会验证保存的参数。
bool renderAudioEnvelope(const AudioEnvelope& envelope, std::int64_t firstLocalSample,
    std::int64_t sampleCount, const std::atomic_bool& cancelled,
    std::vector<std::array<double, 2>>* output, std::string* error,
    int phaseNumerator = 0, int phaseDenominator = 1);

} // 命名空间 sceneforge::media
