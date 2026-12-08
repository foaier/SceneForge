#include "displayscopesplot.h"
#include <QPainter>
#include <QPolygonF>
#include <algorithm>
#include <cmath>

namespace sceneforge::media {
bool drawDisplayScopes(const DisplayScopes& scopes, DisplayScopesPlots* plots, QString* error)
{
    if (error) error->clear();
    const auto fail = [&](const QString& text) { if (error) *error = text; return false; };
    if (!plots || !scopes.pixels || scopes.columns < 1 || scopes.columns > 512
        || scopes.waveform.size() != size_t(scopes.columns) * 256)
        return fail(QStringLiteral("分析图数据不完整。"));
    DisplayScopesPlots result{QImage(512, 256, QImage::Format_RGB32), QImage(scopes.columns, 256, QImage::Format_RGB32)};
    if (result.histogram.isNull() || result.waveform.isNull()) return fail(QStringLiteral("无法分配分析图。"));
    result.histogram.fill(QColor("#16181B")); result.waveform.fill(QColor("#16181B"));
    std::uint64_t maximum = 0;
    for (const auto& channel : scopes.histogram) for (const auto count : channel) maximum = std::max(maximum, count);
    if (!maximum) return fail(QStringLiteral("分析图缺少像素计数。"));
    QPainter painter(&result.histogram); painter.setPen(QColor("#35383D"));
    for (int level : {64, 128, 192}) { painter.drawLine(0, level, 511, level); painter.drawLine(level * 2, 0, level * 2, 255); }
    const QColor colors[] = {QColor("#FF7C7C"), QColor("#84DB8E"), QColor("#79ACFF"), QColor("#ECEDEF")};
    for (size_t channel = 0; channel < 4; ++channel) {
        QPolygonF line; line.reserve(256);
        for (size_t bucket = 0; bucket < 256; ++bucket)
            line.append(QPointF(double(bucket) * 511 / 255, 255 - 255 * std::log1p(double(scopes.histogram[channel][bucket])) / std::log1p(double(maximum))));
        painter.setPen(colors[channel]); painter.drawPolyline(line);
    }
    painter.end();
    const auto peak = *std::max_element(scopes.waveform.begin(), scopes.waveform.end());
    if (!peak) return fail(QStringLiteral("亮度波形缺少像素计数。"));
    for (int x = 0; x < scopes.columns; ++x) for (int bucket = 0; bucket < 256; ++bucket) {
        const auto count = scopes.waveform[size_t(x) * 256 + size_t(bucket)];
        if (count) {
            const auto intensity = int(std::lround(80 + 175 * std::log1p(double(count)) / std::log1p(double(peak))));
            result.waveform.setPixel(x, 255 - bucket, qRgb(intensity * 3 / 4, intensity, intensity * 4 / 5));
        }
    }
    *plots = std::move(result); return true;
}
}
