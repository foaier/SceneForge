#include "framemotionanalysis.h"
#include <QColorSpace>
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>
#include <opencv2/tracking.hpp>
#include <opencv2/video/tracking.hpp>
#include <algorithm>
#include <cmath>
#include <limits>
#include <new>
#include <random>
#include <vector>

namespace sceneforge::media {
namespace {
using Similarity = cv::Matx23d;
bool stopped(const std::atomic_bool* cancelled) { return cancelled && cancelled->load(); }
bool fail(QString* error, const QString& message) { if (error) *error = message; return false; }
bool imageData(const QImage& image, cv::Mat* bgr, cv::Mat* gray, QString* error)
{
    if (image.isNull() || image.format() != QImage::Format_RGBA64 || image.width() < 32 || image.height() < 32
        || image.width() > 1280 || image.height() > 1280 || qint64(image.width()) * image.height() > 1280LL * 720
        || (image.colorSpace().isValid() && image.colorSpace() != QColorSpace(QColorSpace::SRgb)))
        return fail(error, QStringLiteral("运动分析需要 32 像素以上、单边至多 1280、总计至多 921600 像素的 sRGB RGBA64 分析画面。"));
    bgr->create(image.height(), image.width(), CV_8UC3);
    for (int y = 0; y < image.height(); ++y) {
        const auto* source = reinterpret_cast<const QRgba64*>(image.constScanLine(y));
        auto* destination = bgr->ptr<cv::Vec3b>(y);
        for (int x = 0; x < image.width(); ++x) {
            if (source[x].alpha() != 65535)
                return fail(error, QStringLiteral("运动分析需要已完成透明合成的画面，不能用透明像素的隐藏颜色跟踪。"));
            destination[x] = {uchar((source[x].blue() + 128U) / 257U), uchar((source[x].green() + 128U) / 257U),
                uchar((source[x].red() + 128U) / 257U)};
        }
    }
    cv::cvtColor(*bgr, *gray, cv::COLOR_BGR2GRAY); return true;
}
bool validRegion(const QRectF& region)
{
    return std::isfinite(region.x()) && std::isfinite(region.y()) && std::isfinite(region.width()) && std::isfinite(region.height())
        && region.x() >= 0 && region.y() >= 0 && region.width() > 0 && region.height() > 0 && region.right() <= 1 && region.bottom() <= 1;
}
double pixelEdge(double proportion, int length)
{
    const double value = proportion * length, nearest = std::round(value);
    // 本来落在整像素上的比例经过除法和加法后可能略大于整数，不能因此多扩一像素。
    return std::abs(value - nearest) <= 32 * std::numeric_limits<double>::epsilon() * std::max(1., std::abs(value)) ? nearest : value;
}
cv::Point2d apply(const Similarity& m, const cv::Point2f& p)
{ return {m(0,0) * p.x + m(0,1) * p.y + m(0,2), m(1,0) * p.x + m(1,1) * p.y + m(1,2)}; }
bool fit(const std::vector<cv::Point2f>& from, const std::vector<cv::Point2f>& to,
    const std::vector<std::size_t>& indices, Similarity* output)
{
    cv::Point2d a{}, b{};
    for (const auto i : indices) { a += cv::Point2d(from[i]); b += cv::Point2d(to[i]); }
    a *= 1. / indices.size(); b *= 1. / indices.size();
    double denominator = 0, real = 0, imaginary = 0;
    for (const auto i : indices) {
        const auto p = cv::Point2d(from[i]) - a, q = cv::Point2d(to[i]) - b;
        denominator += p.dot(p); real += p.dot(q); imaginary += p.x * q.y - p.y * q.x;
    }
    if (denominator < 200) return false;
    const double c = real / denominator, s = imaginary / denominator, scale = std::hypot(c, s);
    if (!std::isfinite(scale) || scale < .7 || scale > 1.4) return false;
    *output = {c, -s, b.x - c * a.x + s * a.y, s, c, b.y - s * a.x - c * a.y}; return true;
}
std::vector<std::size_t> inliers(const Similarity& model, const std::vector<cv::Point2f>& from,
    const std::vector<cv::Point2f>& to, double threshold)
{
    std::vector<std::size_t> result;
    for (std::size_t i = 0; i < from.size(); ++i) if (cv::norm(apply(model, from[i]) - cv::Point2d(to[i])) <= threshold) result.push_back(i);
    return result;
}
bool cameraMotion(const cv::Mat& previous, const cv::Mat& current, qint64 frame,
    Similarity* transform, int* evidence, double* confidence, const std::atomic_bool* cancelled)
{
    std::vector<cv::Point2f> points, next, back;
    cv::goodFeaturesToTrack(previous, points, 500, .01, 8);
    if (points.size() < 16 || stopped(cancelled)) return false;
    std::vector<uchar> forwardStatus, backwardStatus; std::vector<float> errors;
    cv::calcOpticalFlowPyrLK(previous, current, points, next, forwardStatus, errors, {21, 21}, 3);
    if (stopped(cancelled)) return false;
    cv::calcOpticalFlowPyrLK(current, previous, next, back, backwardStatus, errors, {21, 21}, 3);
    std::vector<cv::Point2f> from, to;
    for (std::size_t i = 0; i < points.size(); ++i)
        if (forwardStatus[i] && backwardStatus[i] && cv::norm(points[i] - back[i]) <= 1.25
            && next[i].x >= 2 && next[i].y >= 2 && next[i].x < current.cols - 2 && next[i].y < current.rows - 2) {
            from.push_back(points[i]); to.push_back(next[i]);
        }
    if (from.size() < 16 || stopped(cancelled)) return false;
    const double threshold = std::clamp(std::min(current.cols, current.rows) * .005, 1.5, 4.);
    std::minstd_rand random(static_cast<unsigned>(frame % 2147483646) + 1);
    std::vector<std::size_t> best;
    for (int attempt = 0; attempt < 512; ++attempt) {
        if (stopped(cancelled)) return false;
        const std::size_t first = random() % from.size(), second = random() % from.size();
        if (first == second) continue;
        Similarity model;
        if (!fit(from, to, {first, second}, &model)) continue;
        auto selected = inliers(model, from, to, threshold);
        if (selected.size() > best.size()) best = std::move(selected);
    }
    if (best.size() < 16 || best.size() < from.size() * .55) return false;
    Similarity model;
    for (int pass = 0; pass < 2; ++pass) {
        if (!fit(from, to, best, &model)) return false;
        best = inliers(model, from, to, threshold);
        if (best.size() < 16 || best.size() < from.size() * .55) return false;
    }
    // 特征集中在一小块移动物体上时不能把它冒充整幅相机运动。
    std::array<bool, 9> cells{};
    for (const auto i : best) cells[std::min(2, int(from[i].y * 3 / current.rows)) * 3 + std::min(2, int(from[i].x * 3 / current.cols))] = true;
    if (std::count(cells.begin(), cells.end(), true) < 4) return false;
    *transform = model; *evidence = int(best.size()); *confidence = double(best.size()) / from.size(); return true;
}
std::array<double, 6> normalized(const Similarity& m, QSize size)
{ return {m(0,0), m(0,1) * size.height() / size.width(), m(0,2) / size.width(),
    m(1,0) * size.width() / size.height(), m(1,1), m(1,2) / size.height()}; }
Similarity composed(const Similarity& after, const Similarity& before)
{
    const cv::Matx33d a(after(0,0),after(0,1),after(0,2),after(1,0),after(1,1),after(1,2),0,0,1);
    const cv::Matx33d b(before(0,0),before(0,1),before(0,2),before(1,0),before(1,1),before(1,2),0,0,1);
    const auto c = a * b; return {c(0,0),c(0,1),c(0,2),c(1,0),c(1,1),c(1,2)};
}
} // 匿名命名空间
struct FrameMotionAnalysis::State {
    FrameMotionSettings settings;
    QSize size;
    qint64 frame = 0;
    bool lost = false;
    cv::Mat previous;
    cv::Ptr<cv::TrackerCSRT> tracker;
    cv::Rect seed;
    Similarity cumulative{1,0,0,0,1,0};
};
FrameMotionAnalysis::FrameMotionAnalysis() = default;
FrameMotionAnalysis::~FrameMotionAnalysis() = default;
bool FrameMotionAnalysis::initialize(const QImage& image, qint64 frame, const FrameMotionSettings& settings,
    FrameMotionObservation* output, QString* error, const std::atomic_bool* cancelled)
{
    if (error) error->clear();
    if (!output || frame < 0 || frame >= 86400LL * 240 || (settings.kind != FrameMotionKind::region && settings.kind != FrameMotionKind::camera))
        return fail(error, QStringLiteral("运动分析的模式、原素材帧或接收对象无效。"));
    if (stopped(cancelled)) return fail(error, QStringLiteral("运动分析已取消。"));
    try {
        auto next = std::make_unique<State>(); cv::Mat bgr;
        if (!imageData(image, &bgr, &next->previous, error)) return false;
        next->settings = settings; next->size = image.size(); next->frame = frame;
        FrameMotionObservation observation; observation.sourceFrame = frame; observation.located = true;
        if (settings.kind == FrameMotionKind::region) {
            if (!validRegion(settings.region)) return fail(error, QStringLiteral("跟踪区域必须位于画面内。"));
            const auto& r = settings.region;
            next->seed = {int(std::floor(pixelEdge(r.x(), image.width()))), int(std::floor(pixelEdge(r.y(), image.height()))), 0, 0};
            next->seed.width = int(std::ceil(pixelEdge(r.right(), image.width()))) - next->seed.x;
            next->seed.height = int(std::ceil(pixelEdge(r.bottom(), image.height()))) - next->seed.y;
            if (next->seed.width < 12 || next->seed.height < 12 || next->seed.area() < 256)
                return fail(error, QStringLiteral("跟踪区域在分析画面中须至少 12×12 且总计 256 像素，请扩大区域或提高分析尺寸。"));
            cv::Scalar mean, deviation; cv::meanStdDev(next->previous(next->seed), mean, deviation);
            if (deviation[0] < 4) return fail(error, QStringLiteral("跟踪区域缺少可辨别纹理，请重新选择对象边缘或细节。"));
            // 保留足够的尺度模型细节，避免小尺寸默认模型把持续缩放误认为固定大小。
            cv::TrackerCSRT::Params parameters; parameters.scale_model_max_area = 4096;
            next->tracker = cv::TrackerCSRT::create(parameters); next->tracker->init(bgr, next->seed);
            observation.region = {double(next->seed.x) / image.width(), double(next->seed.y) / image.height(),
                double(next->seed.width) / image.width(), double(next->seed.height) / image.height()};
        } else {
            std::vector<cv::Point2f> features; cv::goodFeaturesToTrack(next->previous, features, 500, .01, 8);
            if (features.size() < 16) return fail(error, QStringLiteral("种子帧纹理不足，无法可靠分析相机运动。"));
            observation.evidencePoints = int(features.size()); observation.confidence = 1;
        }
        if (stopped(cancelled)) return fail(error, QStringLiteral("运动分析已取消。"));
        m_state = std::move(next); *output = std::move(observation); return true;
    } catch (const cv::Exception&) { return fail(error, QStringLiteral("运动分析初始化失败，请检查画面与跟踪区域。")); }
      catch (const std::bad_alloc&) { return fail(error, QStringLiteral("运动分析工作区内存不足。")); }
}
bool FrameMotionAnalysis::advance(const QImage& image, qint64 frame, FrameMotionObservation* output,
    QString* error, const std::atomic_bool* cancelled)
{
    if (error) error->clear();
    if (!m_state || m_state->lost || !output || image.size() != m_state->size || frame != m_state->frame + 1 || frame >= 86400LL * 240)
        return fail(error, QStringLiteral("分析须按同尺寸原素材帧逐帧前进；未初始化或跟踪丢失时须重新指定种子。"));
    if (stopped(cancelled)) return fail(error, QStringLiteral("运动分析已取消。"));
    try {
        cv::Mat bgr, gray; if (!imageData(image, &bgr, &gray, error)) return false;
        FrameMotionObservation observation; observation.sourceFrame = frame;
        if (m_state->settings.kind == FrameMotionKind::region) {
            cv::Rect region; observation.located = m_state->tracker->update(bgr, region);
            if (observation.located && region.width >= 4 && region.height >= 4 && region.x >= 0 && region.y >= 0
                && region.x + region.width <= image.width() && region.y + region.height <= image.height()) {
                const auto& seed = m_state->seed;
                observation.region = {double(region.x) / image.width(), double(region.y) / image.height(),
                    double(region.width) / image.width(), double(region.height) / image.height()};
                const double sx = double(region.width) / seed.width, sy = double(region.height) / seed.height;
                observation.transform = {sx,0,(region.x - sx * seed.x) / image.width(),0,sy,(region.y - sy * seed.y) / image.height()};
            } else observation.located = false;
        } else {
            Similarity delta;
            observation.located = cameraMotion(m_state->previous, gray, frame, &delta, &observation.evidencePoints, &observation.confidence, cancelled);
            if (observation.located) {
                const auto cumulative = composed(delta, m_state->cumulative);
                const auto scale = std::hypot(cumulative(0,0), cumulative(1,0));
                observation.transform = normalized(cumulative, image.size());
                observation.located = scale >= .1 && scale <= 10 && std::all_of(observation.transform.begin(), observation.transform.end(),
                    [](double value) { return std::isfinite(value) && std::abs(value) <= 10000; });
                if (observation.located) m_state->cumulative = cumulative;
            }
        }
        // CSRT 已更新内部状态后取消不能继续复用；任务层丢弃本次分析，重新开始需初始化。
        if (stopped(cancelled)) { m_state->lost = true; return fail(error, QStringLiteral("运动分析已取消，请重新开始。")); }
        if (!observation.located) {
            observation.region = {}; observation.transform = {1,0,0,0,1,0}; observation.confidence = 0; observation.evidencePoints = 0;
            observation.reason = m_state->settings.kind == FrameMotionKind::region ? QStringLiteral("对象丢失或离开画面，请在此处修正区域并重新分析后续帧。")
                : QStringLiteral("全局运动证据不足或变化过大，请检查遮挡、转场与移动前景，并重新指定分析起点。");
        }
        m_state->frame = frame; m_state->previous = std::move(gray); m_state->lost = !observation.located;
        *output = std::move(observation); return true;
    } catch (const cv::Exception&) { m_state->lost = true; return fail(error, QStringLiteral("运动分析失败，已有结果保持；继续前请重新指定种子。")); }
      catch (const std::bad_alloc&) { m_state->lost = true; return fail(error, QStringLiteral("运动分析工作区内存不足，已有结果保持。")); }
}
} // 命名空间 sceneforge::media
