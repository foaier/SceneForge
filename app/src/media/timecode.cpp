#include "timecode.h"
#include <stdexcept>

namespace sceneforge::media {
namespace {
std::string digits(std::int64_t value, std::size_t width)
{
    auto text = std::to_string(value);
    return std::string(width > text.size() ? width - text.size() : 0, '0') + text;
}
int number(std::string_view text)
{
    int result = 0;
    for (const char digit : text) {
        if (digit < '0' || digit > '9') throw std::invalid_argument("时间码只能使用半角数字和指定分隔符。");
        result = result * 10 + digit - '0';
    }
    return result;
}
}

Timecode::Timecode(FrameRate rate, TimecodeMode mode) : m_clock(rate)
{
    const auto normalized = m_clock.rate();
    if (mode != TimecodeMode::NonDrop && mode != TimecodeMode::Drop)
        throw std::invalid_argument("时间码模式无效。");
    if (normalized.denominator == 1) m_nominal = normalized.numerator;
    else if (normalized == FrameRate{24000, 1001}) m_nominal = 24;
    else if (normalized == FrameRate{30000, 1001}) m_nominal = 30;
    else if (normalized == FrameRate{60000, 1001}) m_nominal = 60;
    else throw std::invalid_argument("此帧率尚未支持时间码，请使用帧数。");
    if (mode == TimecodeMode::Drop) {
        if (normalized != FrameRate{30000, 1001} && normalized != FrameRate{60000, 1001})
            throw std::invalid_argument("DF 时间码仅支持 30000/1001 和 60000/1001 帧率；23.976 使用 NDF。");
        m_drop = m_nominal / 15;
    }
}

std::string Timecode::format(std::int64_t frame) const
{
    if (frame < 0 || frame > m_clock.maximumFrame()) throw std::out_of_range("位置超过剪辑的 24 小时范围。");
    auto label = frame;
    if (m_drop) {
        // 每个非十整分钟跳过 2/4 个编号，实际帧数仍连续；使用十分钟周期避免累积误差。
        const auto tenMinutes = m_nominal * 600 - m_drop * 9;
        const auto remainder = frame % tenMinutes;
        label += frame / tenMinutes * m_drop * 9;
        if (remainder >= m_drop) label += (remainder - m_drop) / (m_nominal * 60 - m_drop) * m_drop;
    }
    const auto frames = label % m_nominal;
    const auto seconds = label / m_nominal;
    return digits(seconds / 3600, 2) + ':' + digits(seconds / 60 % 60, 2) + ':'
        + digits(seconds % 60, 2) + (m_drop ? ';' : ':') + digits(frames, m_nominal > 100 ? 3 : 2);
}

std::int64_t Timecode::parse(std::string_view text) const
{
    const std::size_t frameDigits = m_nominal > 100 ? 3 : 2;
    if (text.size() != 9 + frameDigits || text[2] != ':' || text[5] != ':' || text[8] != (m_drop ? ';' : ':'))
        throw std::invalid_argument("请按 HH:MM:SS:FF（NDF）或 HH:MM:SS;FF（DF）填写；超过 100 fps 时帧号为三位。");
    const int hours = number(text.substr(0, 2)), minutes = number(text.substr(3, 2));
    const int seconds = number(text.substr(6, 2)), frames = number(text.substr(9));
    if (hours > 24 || minutes >= 60 || seconds >= 60 || frames >= m_nominal)
        throw std::invalid_argument("时间码的时、分、秒或帧号超出范围。");
    if (m_drop && minutes % 10 != 0 && seconds == 0 && frames < m_drop)
        throw std::invalid_argument("该 DF 编号不存在：非十整分钟开头须跳过 2 帧（29.97）或 4 帧（59.94）编号。");
    const auto totalMinutes = std::int64_t(hours) * 60 + minutes;
    const auto frame = (totalMinutes * 60 + seconds) * m_nominal + frames
        - m_drop * (totalMinutes - totalMinutes / 10);
    if (frame > m_clock.maximumFrame()) throw std::out_of_range("位置超过剪辑的 24 小时范围。");
    return frame;
}

} // 命名空间 sceneforge::media
