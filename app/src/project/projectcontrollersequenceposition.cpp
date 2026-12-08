#include "projectcontroller.h"
#include "../media/timecode.h"
#include <algorithm>
#include <stdexcept>

namespace sceneforge::project {

QVariantMap ProjectController::convertSequencePosition(const QString& text, int numerator, int denominator,
    const QString& fromMode, const QString& toMode) const
{
    try {
        const QStringList modes{"frames", "ndf", "df"};
        if (!modes.contains(fromMode) || !modes.contains(toMode)) throw std::invalid_argument("位置显示模式无效。");
        const media::FrameTime clock({numerator, denominator});
        const auto input = text.trimmed();
        std::int64_t frame = 0;
        if (fromMode == "frames") {
            bool ok = false;
            frame = input.toLongLong(&ok);
            if (!ok || input.isEmpty() || !std::all_of(input.cbegin(), input.cend(), [](QChar c) { return c >= u'0' && c <= u'9'; }))
                throw std::invalid_argument("帧数须为非负整数，不接受小数或指数写法。");
        } else frame = media::Timecode(clock.rate(), fromMode == "df" ? media::TimecodeMode::Drop : media::TimecodeMode::NonDrop)
            .parse(input.toStdString());
        if (frame < 0 || frame > clock.maximumFrame()) throw std::out_of_range("位置超过剪辑的 24 小时范围。");
        const auto output = toMode == "frames" ? QString::number(frame)
            : QString::fromStdString(media::Timecode(clock.rate(), toMode == "df" ? media::TimecodeMode::Drop : media::TimecodeMode::NonDrop).format(frame));
        return {{"ok", true}, {"text", output}, {"frame", QVariant::fromValue<qint64>(frame)}};
    } catch (const std::exception& error) {
        return {{"ok", false}, {"error", QString::fromUtf8(error.what())}};
    }
}

} // 命名空间 sceneforge::project
