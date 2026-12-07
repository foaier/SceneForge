#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace sceneforge::probe {

struct ColorDisplayInput {
    int width = 320;
    int height = 180;
    int matrix = 1;
    int primaries = 1;
    int transfer = 1;
};

// 原型明确输出全范围 sRGB/Rec.709 原色；HDR 峰值策略由调用者选择，不推断显示器能力。
class ColorDisplayTransform final {
public:
    explicit ColorDisplayTransform(const ColorDisplayInput &input);
    ~ColorDisplayTransform();
    ColorDisplayTransform(const ColorDisplayTransform &) = delete;
    ColorDisplayTransform &operator=(const ColorDisplayTransform &) = delete;
    std::vector<std::uint16_t> convert(const std::uint8_t *yuv420p10, int position);
    [[nodiscard]] std::string description() const;

private:
    struct State;
    std::unique_ptr<State> state_;
};

} // 命名空间 sceneforge::probe
