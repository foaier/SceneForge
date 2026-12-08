#include "chromakeyframe.h"
#include <QColorSpace>
#include <algorithm>
#include <cmath>
#include <deque>
#include <new>
#include <vector>

namespace sceneforge::media {
namespace {
// 有界可分离滤波；极值使用单调队列，避免大半径下每像素扫描整个邻域。
bool filterMatte(const std::vector<float>& input, int width, int height, int radius, bool horizontal,
    int mode, std::vector<float>* output, const std::atomic_bool* cancelled)
{
    const auto at = [&](int line, int point) { return horizontal ? size_t(line) * width + point : size_t(point) * width + line; };
    const int lines = horizontal ? height : width, length = horizontal ? width : height;
    for (int line = 0; line < lines; ++line) {
        if (cancelled && cancelled->load()) return false;
        if (mode == 0) {
            double sum = 0;
            for (int p = -radius; p <= radius; ++p) sum += input[at(line, std::clamp(p, 0, length - 1))];
            for (int p = 0; p < length; ++p) {
                (*output)[at(line, p)] = float(sum / (2 * radius + 1));
                sum += input[at(line, std::min(p + radius + 1, length - 1))] - input[at(line, std::max(p - radius, 0))];
            }
        } else {
            std::deque<int> candidates;
            for (int p = -radius; p < length + radius; ++p) {
                const auto value = input[at(line, std::clamp(p, 0, length - 1))];
                while (!candidates.empty()) {
                    const auto previous = input[at(line, std::clamp(candidates.back(), 0, length - 1))];
                    if (mode < 0 ? previous < value : previous > value) break;
                    candidates.pop_back();
                }
                candidates.push_back(p);
                while (candidates.front() < p - 2 * radius) candidates.pop_front();
                if (p >= radius) (*output)[at(line, p - radius)] = input[at(line, std::clamp(candidates.front(), 0, length - 1))];
            }
        }
    }
    return true;
}
}
bool validChromaKeySettings(const ChromaKeySettings& s)
{
    const auto unit = [](double v) { return std::isfinite(v) && v >= 0 && v <= 1; };
    return std::all_of(s.color.cbegin(), s.color.cend(), unit) && unit(s.similarity) && unit(s.softness)
        && unit(s.spill) && unit(s.strength) && s.edgeRadius >= -128 && s.edgeRadius <= 128
        && s.featherRadius >= 0 && s.featherRadius <= 128;
}
bool keyDisplayFrame(const QImage& input, const ChromaKeySettings& s, QImage* output,
    QString* error, const std::atomic_bool* cancelled)
{
    if (error) error->clear();
    const auto fail = [&](const QString& text) { if (error) *error = text; return false; };
    const auto stopped = [&] { return cancelled && cancelled->load(); };
    if (!output || input.isNull() || input.format() != QImage::Format_RGBA64 || !validChromaKeySettings(s)
        || input.width() > 8192 || input.height() > 8192 || qint64(input.width()) * input.height() > 16LL * 1024 * 1024
        || (input.colorSpace().isValid() && input.colorSpace() != QColorSpace(QColorSpace::SRgb)))
        return fail(QStringLiteral("色键需要有效的 16 位 sRGB 画面、取色与边缘参数。"));
    if (stopped()) return fail(QStringLiteral("色键处理已取消。"));
    if (s.strength == 0) { *output = input; return true; }
    try {
        std::vector<float> matte(size_t(input.width()) * input.height());
        for (int y = 0; y < input.height(); ++y) {
            if (stopped()) return fail(QStringLiteral("色键处理已取消。"));
            const auto* row = reinterpret_cast<const QRgba64*>(input.constScanLine(y));
            for (int x = 0; x < input.width(); ++x) {
                const auto pixel = row[x];
                const double r = pixel.red() / 65535. - s.color[0], g = pixel.green() / 65535. - s.color[1], b = pixel.blue() / 65535. - s.color[2];
                const double distance = std::sqrt((r * r + g * g + b * b) / 3.);
                const double t = s.softness == 0 ? double(distance > s.similarity) : std::clamp((distance - s.similarity) / s.softness, 0., 1.);
                // 原有透明像素不作为可扩展的前景；之后仍乘回原 alpha，绝不把原透明区域变实。
                matte[size_t(y) * input.width() + x] = pixel.alpha() ? float(t * t * (3 - 2 * t)) : 0;
            }
        }
        if (s.edgeRadius || s.featherRadius) {
            std::vector<float> temporary(matte.size());
            const auto filter = [&](int radius, int mode) {
                return filterMatte(matte, input.width(), input.height(), radius, true, mode, &temporary, cancelled)
                    && filterMatte(temporary, input.width(), input.height(), radius, false, mode, &matte, cancelled);
            };
            if (s.edgeRadius && !filter(std::abs(s.edgeRadius), s.edgeRadius < 0 ? -1 : 1)) return fail(QStringLiteral("色键边缘处理已取消。"));
            if (s.featherRadius && !filter(s.featherRadius, 0)) return fail(QStringLiteral("色键羽化已取消。"));
        }
        auto result = input.copy(); if (result.isNull()) return fail(QStringLiteral("无法分配色键结果画面。"));
        const auto dominant = size_t(std::max_element(s.color.cbegin(), s.color.cend()) - s.color.cbegin());
        const auto otherA = (dominant + 1) % 3, otherB = (dominant + 2) % 3;
        const double keyExcess = std::max(0., s.color[dominant] - std::max(s.color[otherA], s.color[otherB]));
        for (int y = 0; y < result.height(); ++y) {
            if (stopped()) return fail(QStringLiteral("色键处理已取消。"));
            auto* row = reinterpret_cast<QRgba64*>(result.scanLine(y));
            for (int x = 0; x < result.width(); ++x) {
                const auto pixel = row[x]; if (!pixel.alpha()) continue;
                const double coverage = std::clamp(double(matte[size_t(y) * result.width() + x]), 0., 1.);
                std::array<double, 3> channels{double(pixel.red()), double(pixel.green()), double(pixel.blue())};
                const double excess = std::max(0., channels[dominant] - std::max(channels[otherA], channels[otherB]));
                channels[dominant] -= excess * keyExcess * s.spill * s.strength * (1 - coverage);
                row[x] = QRgba64::fromRgba64(quint16(std::lround(channels[0])), quint16(std::lround(channels[1])), quint16(std::lround(channels[2])),
                    quint16(std::lround(pixel.alpha() * std::lerp(1., coverage, s.strength))));
            }
        }
        if (stopped()) return fail(QStringLiteral("色键处理已取消。"));
        *output = std::move(result); return true;
    } catch (const std::bad_alloc&) { return fail(QStringLiteral("色键工作区内存不足，原画面保持。")); }
}
} // 命名空间 sceneforge::media
