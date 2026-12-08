#include "maskframe.h"
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cmath>
#include <new>
#include <vector>

namespace sceneforge::media {
namespace {
bool valid(const FrameMaskSettings& settings)
{
    if (settings.contours.isEmpty() || settings.contours.size() > 128 || settings.featherRadius < 0 || settings.featherRadius > 128
        || !std::isfinite(settings.opacity) || settings.opacity < 0 || settings.opacity > 1
        || !std::isfinite(settings.strength) || settings.strength < 0 || settings.strength > 1) return false;
    qsizetype points = 0;
    for (const auto& contour : settings.contours) {
        points += contour.size(); if (contour.size() < 3 || points > 4096) return false;
        for (const auto& point : contour) if (!std::isfinite(point.x()) || !std::isfinite(point.y())
            || point.x() < -4 || point.x() > 4 || point.y() < -4 || point.y() > 4) return false;
    }
    return true;
}
// 滑动和保持每像素固定工作量，避免半径增大后逐像素扫描整个邻域。
bool blur(const std::vector<double>& input, int width, int height, int radius, bool horizontal,
    std::vector<double>* output, const std::atomic_bool* cancelled)
{
    const auto index = [&](int line, int point) {
        return horizontal ? size_t(line) * width + point : size_t(point) * width + line;
    };
    const int lines = horizontal ? height : width, length = horizontal ? width : height, span = radius * 2 + 1;
    for (int line = 0; line < lines; ++line) {
        if (cancelled && cancelled->load()) return false;
        double sum = 0;
        for (int point = -radius; point <= radius; ++point) sum += input[index(line, std::clamp(point, 0, length - 1))];
        for (int point = 0; point < length; ++point) {
            (*output)[index(line, point)] = sum / span;
            sum += input[index(line, std::min(point + radius + 1, length - 1))]
                - input[index(line, std::max(point - radius, 0))];
        }
    }
    return true;
}
}
bool applyFrameMask(const QImage& input, const FrameMaskSettings& settings, QImage* output,
    QString* error, const std::atomic_bool* cancelled)
{
    if (error) error->clear();
    const auto fail = [&](const QString& text) { if (error) *error = text; return false; };
    const auto stopped = [&] { return cancelled && cancelled->load(); };
    if (!output || input.isNull() || input.format() != QImage::Format_RGBA64 || input.width() > 8192 || input.height() > 8192
        || qint64(input.width()) * input.height() > 16LL * 1024 * 1024 || !valid(settings))
        return fail(QStringLiteral("遮罩需要有效的 16 位画面、轮廓、羽化半径及强度。"));
    if (stopped()) return fail(QStringLiteral("遮罩处理已取消。"));
    if (settings.strength == 0) { *output = input; return true; }
    QImage raster(input.size(), QImage::Format_ARGB32_Premultiplied); raster.fill(Qt::transparent);
    QPainter painter(&raster);
    if (!painter.isActive()) return fail(QStringLiteral("无法分配遮罩栅格。"));
    painter.setRenderHint(QPainter::Antialiasing); painter.setPen(Qt::NoPen); painter.setBrush(Qt::white);
    QPainterPath path; path.setFillRule(Qt::OddEvenFill);
    for (const auto& contour : settings.contours) {
        QPolygonF pixels; pixels.reserve(contour.size());
        for (const auto& point : contour) pixels.append({point.x() * input.width(), point.y() * input.height()});
        path.addPolygon(pixels); path.closeSubpath();
    }
    painter.drawPath(path); painter.end();
    try {
        std::vector<double> alpha(size_t(input.width()) * input.height());
        for (int y = 0; y < input.height(); ++y) {
            if (stopped()) return fail(QStringLiteral("遮罩处理已取消。"));
            const auto* row = reinterpret_cast<const QRgb*>(raster.constScanLine(y));
            for (int x = 0; x < input.width(); ++x) {
                const double coverage = qAlpha(row[x]) / 255.;
                alpha[size_t(y) * input.width() + x] = settings.inverted ? 1 - coverage : coverage;
            }
        }
        if (settings.featherRadius) {
            std::vector<double> temporary(alpha.size());
            if (!blur(alpha, input.width(), input.height(), settings.featherRadius, true, &temporary, cancelled)
                || !blur(temporary, input.width(), input.height(), settings.featherRadius, false, &alpha, cancelled))
                return fail(QStringLiteral("遮罩羽化已取消。"));
        }
        auto result = input.copy(); if (result.isNull()) return fail(QStringLiteral("无法分配遮罩结果画面。"));
        for (int y = 0; y < input.height(); ++y) {
            if (stopped()) return fail(QStringLiteral("遮罩处理已取消。"));
            auto* row = reinterpret_cast<QRgba64*>(result.scanLine(y));
            for (int x = 0; x < input.width(); ++x) {
                const double mask = std::clamp(alpha[size_t(y) * input.width() + x], 0., 1.) * settings.opacity;
                row[x].setAlpha(quint16(std::lround(row[x].alpha() * std::lerp(1., mask, settings.strength))));
            }
        }
        if (stopped()) return fail(QStringLiteral("遮罩处理已取消。"));
        *output = std::move(result); return true;
    } catch (const std::bad_alloc&) { return fail(QStringLiteral("遮罩工作区内存不足，原画面保持。")); }
}
}
