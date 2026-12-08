#pragma once

#include "frametime.h"
#include <string>
#include <string_view>

namespace sceneforge::media {

enum class TimecodeMode { NonDrop, Drop };

// 时间码只转换显示编号，不改动帧或声音采样；超过午夜不回绕为零。
class Timecode final {
public:
    Timecode(FrameRate rate, TimecodeMode mode);
    std::string format(std::int64_t frame) const;
    std::int64_t parse(std::string_view text) const;
private:
    FrameTime m_clock;
    int m_nominal = 0;
    int m_drop = 0;
};

} // 命名空间 sceneforge::media
