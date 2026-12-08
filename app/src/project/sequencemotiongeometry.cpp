#include "sequencemotiongeometry.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace sceneforge::project {
namespace {
QPointF mapped(const MotionMatrix& m, QPointF p)
{ return {m[0]*p.x()+m[1]*p.y()+m[2],m[3]*p.x()+m[4]*p.y()+m[5]}; }
MotionMatrix compose(const MotionMatrix& a, const MotionMatrix& b)
{ return {a[0]*b[0]+a[1]*b[3],a[0]*b[1]+a[1]*b[4],a[0]*b[2]+a[1]*b[5]+a[2],
    a[3]*b[0]+a[4]*b[3],a[3]*b[1]+a[4]*b[4],a[3]*b[2]+a[4]*b[5]+a[5]}; }
MotionMatrix inverse(const MotionMatrix& m)
{
    const double d = m[0]*m[4]-m[1]*m[3];
    return {m[4]/d,-m[1]/d,(m[1]*m[5]-m[4]*m[2])/d,-m[3]/d,m[0]/d,(m[3]*m[2]-m[0]*m[5])/d};
}
MotionMatrix pose(QPointF center, double angle, double scale, double aspect)
{
    const double a = std::cos(angle)*scale, b = -std::sin(angle)*scale/aspect, c = std::sin(angle)*scale*aspect;
    return {a,b,center.x()-.5*(a+b),c,a,center.y()-.5*(c+a)};
}
bool finite(double n, double minimum, double maximum) { return std::isfinite(n) && n >= minimum && n <= maximum; }
}
bool sequenceStabilizationMatrix(const SequenceMotionTrack& track, qint64 frame, const StabilizationSettings& s,
    MotionMatrix* output, QString* error)
{
    if (error) error->clear();
    const auto fail = [&](const QString& text) { if (error) *error = text; return false; };
    if (!output || !validateSequenceMotionTrack(track,86400LL*240,error)) return false;
    if (track.settings.kind != media::FrameMotionKind::camera || (s.mode != "smooth" && s.mode != "lock")
        || s.radius < 0 || s.radius > 120 || !finite(s.strength,0,1) || !finite(s.zoom,1,4)
        || !finite(s.offsetX,-1,1) || !finite(s.offsetY,-1,1) || !finite(s.rotation,-180,180))
        return fail(QStringLiteral("稳定模式、平滑半径或手工修偏参数无效。"));
    const auto* current = sequenceMotionObservation(track,frame);
    if (!current) return fail(QStringLiteral("当前帧没有可靠相机轨迹，请缩小作用范围、重新分析或关闭稳定。"));
    const double aspect = double(track.analysisSize.width()) / track.analysisSize.height();
    const auto center = mapped(current->transform,{.5,.5});
    const auto angle = std::atan2(current->transform[3]/aspect,current->transform[0]);
    const auto logScale = std::log(std::hypot(current->transform[0],current->transform[3]/aspect));
    QPointF targetCenter(.5,.5); double targetAngle = 0, targetLogScale = 0;
    if (s.mode == "smooth") {
        const qint64 index = frame-track.firstFrame;
        const qint64 locatedCount = track.result.observations.size() - (track.result.complete ? 0 : 1);
        const qint64 first = std::max<qint64>(0,index-s.radius), last = std::min<qint64>(locatedCount-1,index+s.radius);
        double total = 0, unwrapped = 0, previous = 0, currentUnwrapped = 0;
        targetCenter = {}; targetAngle = 0;
        // 从种子到窗口展开角度，跨越 ±180° 不会把平滑路径拉回反方向。
        for (qint64 i = 0; i <= last; ++i) {
            const auto& m = track.result.observations[i].transform;
            const double rawAngle = std::atan2(m[3]/aspect,m[0]);
            if (i == 0) unwrapped = rawAngle;
            else unwrapped += std::remainder(rawAngle-previous,2*std::numbers::pi);
            previous = rawAngle; if (i == index) currentUnwrapped = unwrapped;
            if (i < first) continue;
            const double weight = s.radius+1-std::abs(i-index);
            targetCenter += mapped(m,{.5,.5}) * weight; targetAngle += unwrapped * weight;
            targetLogScale += std::log(std::hypot(m[0],m[3]/aspect)) * weight; total += weight;
        }
        targetCenter /= total; targetAngle = angle + targetAngle/total-currentUnwrapped; targetLogScale /= total;
    }
    const auto target = pose(center+(targetCenter-center)*s.strength,angle+(targetAngle-angle)*s.strength,
        std::exp(std::lerp(logScale,targetLogScale,s.strength)),aspect);
    const auto corrected = compose(pose({.5+s.offsetX,.5+s.offsetY},s.rotation*std::numbers::pi/180,s.zoom,aspect),
        compose(target,inverse(current->transform)));
    if (!std::all_of(corrected.begin(),corrected.end(),[](double value) { return std::isfinite(value) && std::abs(value) <= 10000; }))
        return fail(QStringLiteral("稳定映射超出画面处理范围，请减小修偏或重新分析。"));
    *output = corrected; return true;
}
bool sequenceTrackedContours(const SequenceMotionTrack& track, qint64 frame, const QList<QPolygonF>& contours,
    QPointF offset, QPointF scale, QList<QPolygonF>* output, QString* error)
{
    if (error) error->clear();
    const auto fail = [&](const QString& text) { if (error) *error = text; return false; };
    if (!output || !validateSequenceMotionTrack(track,86400LL*240,error)) return false;
    if (track.settings.kind != media::FrameMotionKind::region || !finite(offset.x(),-1,1) || !finite(offset.y(),-1,1)
        || !finite(scale.x(),.1,10) || !finite(scale.y(),.1,10) || contours.isEmpty() || contours.size() > 128)
        return fail(QStringLiteral("跟踪轮廓或手工修偏参数无效。"));
    const auto* sample = sequenceMotionObservation(track,frame);
    if (!sample) return fail(QStringLiteral("当前帧跟踪丢失或尚未分析，请修正区域后重新分析或缩小效果范围。"));
    const auto center = sample->region.center(); QList<QPolygonF> result; qsizetype points = 0;
    for (const auto& contour : contours) {
        points += contour.size(); if (contour.size() < 3 || points > 4096) return fail(QStringLiteral("跟踪轮廓数量无效。"));
        QPolygonF transformed;
        for (const auto& p : contour) {
            if (!finite(p.x(),-4,4) || !finite(p.y(),-4,4)) return fail(QStringLiteral("种子轮廓坐标无效。"));
            const auto tracked = mapped(sample->transform,p)-center;
            const QPointF corrected(center.x()+tracked.x()*scale.x()+offset.x(),center.y()+tracked.y()*scale.y()+offset.y());
            if (!finite(corrected.x(),-4,4) || !finite(corrected.y(),-4,4)) return fail(QStringLiteral("修偏后的轮廓超出处理范围，请减小修偏或修改种子形状。"));
            transformed.append(corrected);
        }
        result.append(transformed);
    }
    *output = std::move(result); return true;
}
}
