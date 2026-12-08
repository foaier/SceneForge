#include "sequencesubtitlestyle.h"
#include <algorithm>
#include <cmath>

namespace sceneforge::project {
bool validateSequenceSubtitleStyle(const SequenceSubtitleStyle& style, QString* error)
{
    if (error) error->clear();
    const auto fail = [&](const QString& text) { if (error) *error = text; return false; };
    const auto bounded = [](double v, double low, double high) { return std::isfinite(v) && v >= low && v <= high; };
    const auto color = [](const QString& v) {
        return v.size() == 9 && v.startsWith('#') && std::all_of(v.cbegin() + 1, v.cend(), [](QChar c) {
            return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F');
        });
    };
    if (!bounded(style.x,-2,2) || !bounded(style.y,-2,2) || !bounded(style.width,.001,4)
        || !bounded(style.height,.001,4) || !bounded(style.fontSize,.005,1) || !color(style.color) || !color(style.background)
        || style.fontFamily.size() > 200 || style.fontFamily.contains(QChar::Null)
        || (!style.fontFamily.isEmpty() && style.fontFamily.trimmed().isEmpty())
        || !QStringList{"left","center","right"}.contains(style.alignment))
        return fail(QStringLiteral("字幕的位置、尺寸、颜色、字体或对齐方式无效。"));
    if (style.animation) {
        if (!validateGraphicAnimation(*style.animation,error)) return false;
        // 字幕动画从每条原字幕的起点求值，裁剪相位由源范围映射确定，不能另写偏移。
        if (style.animation->offset != media::FrameBoundary{})
            return fail(QStringLiteral("字幕动画不能修改来源时间偏移。"));
    }
    return true;
}
SequenceSubtitleStyle defaultSequenceSubtitleStyle(int order)
{
    SequenceSubtitleStyle result;
    result.y = .8 - std::clamp(order,0,19)*.14;
    return result;
}
}
