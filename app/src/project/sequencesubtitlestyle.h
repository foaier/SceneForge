#pragma once
#include "graphicanimation.h"
#include <optional>

namespace sceneforge::project {
// 样式属于剪辑中的字幕关联；正文与时间来源仍由独立字幕轨管理。
struct SequenceSubtitleStyle {
    bool enabled = true;
    double x = .08, y = .8, width = .84, height = .12;
    QString color = "#FFFFFFFF", background = "#B0000000";
    QString fontFamily;
    double fontSize = .045;
    bool bold = false;
    QString alignment = "center";
    std::optional<GraphicAnimation> animation{};
    bool operator==(const SequenceSubtitleStyle&) const = default;
};
bool validateSequenceSubtitleStyle(const SequenceSubtitleStyle& style, QString* error);
// 默认字幕按关联顺序向上排列；显式样式的位置由用户决定。
SequenceSubtitleStyle defaultSequenceSubtitleStyle(int order);
}
