#include "durationtarget.h"

#include <QRegularExpression>
#include <algorithm>
#include <cmath>

namespace sceneforge::project {
namespace {
std::optional<DurationTarget> bounded(double first, double second)
{
    if (!std::isfinite(first) || !std::isfinite(second) || first <= 0 || second <= 0
        || first > 86400 || second > 86400) return std::nullopt;
    return DurationTarget{std::min(first, second), std::max(first, second)};
}
double multiplier(const QString& unit)
{
    const auto normalized = unit.toLower();
    return normalized == QStringLiteral("分钟") || normalized == QStringLiteral("分")
        || normalized == QStringLiteral("min") || normalized == QStringLiteral("m") ? 60.0 : 1.0;
}
} // 匿名命名空间

std::optional<DurationTarget> parseDurationTarget(const QString& value)
{
    const auto text = value.trimmed();
    static const QRegularExpression mixed(QStringLiteral("^(\\d+)\\s*(?:分钟|分)\\s*(\\d+)\\s*秒$"));
    static const QRegularExpression clock(QStringLiteral("^(\\d{1,3}):(\\d{1,2})$"));
    for (const auto& expression : {mixed, clock}) {
        const auto match = expression.match(text);
        if (!match.hasMatch()) continue;
        const double minutes = match.captured(1).toDouble();
        const double seconds = match.captured(2).toDouble();
        if (seconds >= 60) return std::nullopt;
        return bounded(minutes * 60 + seconds, minutes * 60 + seconds);
    }
    static const QRegularExpression range(
        QStringLiteral("^(\\d+(?:\\.\\d+)?)\\s*(?:-|–|~|至)\\s*(\\d+(?:\\.\\d+)?)\\s*(秒|s|分钟|分|min|m)?$"),
        QRegularExpression::CaseInsensitiveOption);
    const auto rangeMatch = range.match(text);
    if (rangeMatch.hasMatch()) {
        const auto unit = multiplier(rangeMatch.captured(3));
        return bounded(rangeMatch.captured(1).toDouble() * unit, rangeMatch.captured(2).toDouble() * unit);
    }
    static const QRegularExpression single(
        QStringLiteral("^(\\d+(?:\\.\\d+)?)\\s*(秒|s|分钟|分|min|m)?$"),
        QRegularExpression::CaseInsensitiveOption);
    const auto match = single.match(text);
    if (!match.hasMatch()) return std::nullopt;
    const auto seconds = match.captured(1).toDouble() * multiplier(match.captured(2));
    return bounded(seconds, seconds);
}
} // 命名空间 sceneforge::project
