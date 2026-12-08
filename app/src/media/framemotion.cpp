#include "framemotion.h"
#include <algorithm>
#include <cmath>

namespace sceneforge::media {
namespace {
bool validRegion(const QRectF& r)
{ return std::isfinite(r.x()) && std::isfinite(r.y()) && std::isfinite(r.width()) && std::isfinite(r.height())
    && r.x() >= 0 && r.y() >= 0 && r.width() > 0 && r.height() > 0 && r.right() <= 1 && r.bottom() <= 1; }
bool validGeometry(const FrameMotionObservation& item, const QRectF& seed, FrameMotionKind kind, QSize size)
{
    const auto& m = item.transform;
    const auto close = [](double a, double b) { return std::abs(a - b) <= 1e-9 * std::max({1.,std::abs(a),std::abs(b)}); };
    if (kind == FrameMotionKind::region) return m[0] > 0 && m[4] > 0 && m[1] == 0 && m[3] == 0
        && close(m[0] * seed.x() + m[2],item.region.x()) && close(m[4] * seed.y() + m[5],item.region.y())
        && close(m[0] * seed.width(),item.region.width()) && close(m[4] * seed.height(),item.region.height());
    // 非方形画面的比例坐标须先消除宽高比，再检查像素空间内的相似变换。
    const double aspect = double(size.width()) / size.height();
    const double scale = std::hypot(m[0],m[3] / aspect);
    return close(m[0],m[4]) && close(m[1] * aspect,-m[3] / aspect) && scale >= .1 && scale <= 10;
}
}
QString sequenceMotionAlgorithm(FrameMotionKind kind)
{
    switch (kind) {
    case FrameMotionKind::region: return QStringLiteral("opencv-4.12.0-csrt-scale4096-v1");
    case FrameMotionKind::camera: return QStringLiteral("opencv-4.12.0-lk-similarity-ransac-v1");
    }
    return {};
}
bool validateFrameMotionResult(const FrameMotionResult& result, const FrameMotionSettings& settings,
    QSize size, qint64 first, qint64 end, QString* error)
{
    if (error) error->clear();
    const auto fail = [&] { if (error) *error = QStringLiteral("运动轨迹的来源范围、算法、几何或丢失状态无效。"); return false; };
    if (size.width() < 32 || size.height() < 32 || size.width() > 1280 || size.height() > 1280
        || qint64(size.width()) * size.height() > 921600 || first < 0 || first > 86400LL * 240 || end <= first
        || end > 86400LL * 240 || end - first < 2 || end - first > 10000
        || sequenceMotionAlgorithm(settings.kind).isEmpty() || result.algorithm != sequenceMotionAlgorithm(settings.kind)
        || (settings.kind == FrameMotionKind::region && !validRegion(settings.region))
        || (settings.kind == FrameMotionKind::camera && settings.region != QRectF{})
        || result.observations.isEmpty() || result.observations.size() > end - first || !result.observations[0].located) return fail();
    const auto seed = result.observations[0].region;
    if (settings.kind == FrameMotionKind::region) {
        const auto& wanted = settings.region;
        const double dx = 1.000000001 / size.width(), dy = 1.000000001 / size.height();
        if (!validRegion(seed) || std::abs(seed.x() - wanted.x()) > dx || std::abs(seed.right() - wanted.right()) > dx
            || std::abs(seed.y() - wanted.y()) > dy || std::abs(seed.bottom() - wanted.bottom()) > dy) return fail();
    }
    for (qsizetype i = 0; i < result.observations.size(); ++i) {
        const auto& item = result.observations[i];
        if (item.sourceFrame != first + i || !std::isfinite(item.confidence) || item.confidence < 0 || item.confidence > 1
            || item.evidencePoints < 0 || item.evidencePoints > 500 || item.reason.size() > 1024 || item.reason.contains(QChar::Null)
            || !std::all_of(item.transform.begin(),item.transform.end(),[](double v) { return std::isfinite(v) && std::abs(v) <= 10000; })) return fail();
        if (item.located) {
            const double determinant = item.transform[0] * item.transform[4] - item.transform[1] * item.transform[3];
            if (determinant < 1e-6 || !item.reason.isEmpty() || !validGeometry(item,seed,settings.kind,size)) return fail();
            if (settings.kind == FrameMotionKind::region) {
                if (!validRegion(item.region) || item.evidencePoints || item.confidence != 0) return fail();
            } else if (item.region != QRectF{} || item.evidencePoints < 16 || item.confidence < .55) return fail();
        } else if (i + 1 != result.observations.size() || item.reason.isEmpty() || item.region != QRectF{}
            || item.transform != std::array<double,6>{1,0,0,0,1,0} || item.evidencePoints || item.confidence != 0) return fail();
    }
    if (result.observations.first().transform != std::array<double,6>{1,0,0,0,1,0}
        || result.complete != result.observations.last().located || (result.complete && result.observations.size() != end - first)) return fail();
    return true;
}
}
