#include "../src/media/framemotionanalysis.h"
#include <QColorSpace>
#include <QCoreApplication>
#include <QLineF>
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <stdexcept>

using namespace sceneforge::media;
namespace {
void require(bool condition, const QString& message)
{ if (!condition) throw std::runtime_error(message.toStdString()); }
QImage image(const cv::Mat& bgr)
{
    QImage result(bgr.cols, bgr.rows, QImage::Format_RGBA64); result.setColorSpace(QColorSpace::SRgb);
    for (int y = 0; y < bgr.rows; ++y) {
        auto* row = reinterpret_cast<QRgba64*>(result.scanLine(y));
        for (int x = 0; x < bgr.cols; ++x) {
            const auto p = bgr.at<cv::Vec3b>(y, x); row[x] = QRgba64::fromRgba64(p[2] * 257U, p[1] * 257U, p[0] * 257U, 65535);
        }
    }
    return result;
}
cv::Mat textured(int width, int height, int low, int high, std::uint64_t seed)
{
    cv::Mat result(height, width, CV_8UC3); cv::RNG random(seed); random.fill(result, cv::RNG::UNIFORM, low, high);
    cv::GaussianBlur(result, result, {3, 3}, .65); return result;
}
QPointF mapped(const std::array<double, 6>& m, QPointF p)
{ return {m[0] * p.x() + m[1] * p.y() + m[2], m[3] * p.x() + m[4] * p.y() + m[5]}; }
QRectF normalized(const cv::Rect& region, QSize size)
{ return {double(region.x) / size.width(), double(region.y) / size.height(), double(region.width) / size.width(), double(region.height) / size.height()}; }
bool same(const FrameMotionObservation& a, const FrameMotionObservation& b)
{ return a.sourceFrame == b.sourceFrame && a.located == b.located && a.region == b.region && a.transform == b.transform
    && a.evidencePoints == b.evidencePoints && a.confidence == b.confidence && a.reason == b.reason; }
void camera()
{
    const auto original = textured(480, 270, 20, 235, 73); const QImage first = image(original), untouched = first.copy();
    FrameMotionAnalysis analysis; FrameMotionObservation observation; QString error;
    require(analysis.initialize(first, 11, {FrameMotionKind::camera, {}}, &observation, &error), error);
    require(observation.located && observation.sourceFrame == 11 && observation.evidencePoints >= 16, "camera seed not located");
    double worst = 0;
    for (int index = 1; index <= 24; ++index) {
        const double angle = .13 * index + std::sin(index * .8) * 1.1, scale = 1 + .002 * index;
        auto transform = cv::getRotationMatrix2D({240, 135}, angle, scale);
        transform.at<double>(0, 2) += index * .6 + std::sin(index) * 2.2;
        transform.at<double>(1, 2) += std::cos(index * .7) * 2.5;
        cv::Mat current; cv::warpAffine(original, current, transform, original.size(), cv::INTER_LINEAR, cv::BORDER_REFLECT101);
        // 独立移动前景不能主导全局相机运动估计。
        cv::rectangle(current, {310 + index % 5, 30 + index * 3, 60, 40}, {230, 30, 50}, cv::FILLED);
        const auto frame = image(current);
        require(analysis.advance(frame, 11 + index, &observation, &error) && observation.located,
            QStringLiteral("camera frame %1: %2 / %3").arg(index).arg(error, observation.reason));
        require(observation.evidencePoints >= 16 && observation.confidence >= .55 && observation.confidence <= 1, "camera evidence invalid");
        // 以造片时的已知仿射矩阵验算四处位置，不调用分析实现或光流生成参考。
        for (const QPointF p : {QPointF(.2,.2), QPointF(.8,.2), QPointF(.2,.8), QPointF(.8,.8)}) {
            const auto actual = mapped(observation.transform, p);
            const double x = p.x() * 480, y = p.y() * 270;
            const QPointF expected(transform.at<double>(0,0) * x + transform.at<double>(0,1) * y + transform.at<double>(0,2),
                transform.at<double>(1,0) * x + transform.at<double>(1,1) * y + transform.at<double>(1,2));
            const double distance = std::hypot(actual.x() * 480 - expected.x(), actual.y() * 270 - expected.y());
            worst = std::max(worst, distance); require(distance < 1.5, QStringLiteral("camera truth error %1 px at frame %2").arg(distance).arg(index));
        }
    }
    require(first == untouched, "camera mutated source");
    QImage blank(first.size(), QImage::Format_RGBA64); blank.fill(Qt::black);
    require(analysis.advance(blank, 36, &observation, &error) && !observation.located && !observation.reason.isEmpty()
        && observation.transform == std::array<double,6>{1,0,0,0,1,0}, "camera loss not explicit");
    const auto lost = observation;
    require(!analysis.advance(first, 37, &observation, &error) && same(observation, lost), "camera continued from missing pose");
    std::cout << "PASS camera translation/rotation/scale, moving foreground rejection, normalized geometry, loss; worst=" << worst << " px\n";
}
void tracking()
{
    const auto background = textured(320, 180, 12, 48, 127), target = textured(64, 48, 80, 250, 983);
    const auto picture = [&](int index, cv::Rect* rect) {
        const double scale = std::pow(1.015, index);
        *rect = {32 + index * 4, 45 + index / 2, int(std::lround(64 * scale)), int(std::lround(48 * scale))};
        auto result = background.clone(); cv::Mat scaled; cv::resize(target, scaled, rect->size()); scaled.copyTo(result(*rect)); return image(result);
    };
    FrameMotionAnalysis analysis; FrameMotionObservation observation; QString error; cv::Rect seed;
    const auto first = picture(0, &seed); const auto untouched = first.copy(); const auto initial = normalized(seed, first.size());
    require(analysis.initialize(first, 100, {FrameMotionKind::region, initial}, &observation, &error), error);
    require(observation.region == initial, "tracking seed region differs"); double worst = 1;
    for (int index = 1; index <= 20; ++index) {
        cv::Rect rect; const auto current = picture(index, &rect); const auto expected = normalized(rect, current.size());
        require(analysis.advance(current, 100 + index, &observation, &error) && observation.located,
            QStringLiteral("tracker frame %1: %2 / %3").arg(index).arg(error, observation.reason));
        const auto intersection = observation.region.intersected(expected);
        const double area = intersection.width() * intersection.height();
        const double iou = area / (observation.region.width() * observation.region.height() + expected.width() * expected.height() - area);
        worst = std::min(worst, iou); require(iou > .7,
            QStringLiteral("tracking truth overlap %1 at frame %2; observed %3,%4 %5x%6; expected %7,%8 %9x%10")
                .arg(iou).arg(index).arg(observation.region.x()*320).arg(observation.region.y()*180)
                .arg(observation.region.width()*320).arg(observation.region.height()*180).arg(rect.x).arg(rect.y).arg(rect.width).arg(rect.height));
        require(QLineF(mapped(observation.transform, initial.topLeft()), observation.region.topLeft()).length() < 1e-12
            && QLineF(mapped(observation.transform, initial.bottomRight()), observation.region.bottomRight()).length() < 1e-12,
            "tracked transform differs from region corners");
        require(observation.confidence == 0, "CSRT fabricated confidence probability");
    }
    QImage hidden(first.size(), QImage::Format_RGBA64); hidden.fill(Qt::black);
    require(analysis.advance(hidden, 121, &observation, &error) && !observation.located && !observation.reason.isEmpty(), "fully occluded target was treated as located");
    const auto lost = observation;
    require(!analysis.advance(first, 122, &observation, &error) && same(observation, lost), "lost tracker silently reacquired");
    cv::Rect corrected; const auto newSeed = picture(12, &corrected);
    require(analysis.initialize(newSeed, 122, {FrameMotionKind::region, normalized(corrected, newSeed.size())}, &observation, &error), error);
    cv::Rect next; require(analysis.advance(picture(13, &next), 123, &observation, &error) && observation.located, "corrected region cannot resume");
    require(first == untouched, "tracking changed source");
    std::cout << "PASS translated/scaling object, region geometry, full occlusion/loss, explicit corrected seed; minimum IoU=" << worst << '\n';
}
void guards()
{
    const auto frame = image(textured(320, 180, 20, 220, 73));
    FrameMotionAnalysis analysis; FrameMotionObservation output; output.reason = "keep"; output.sourceFrame = 777;
    const auto original = output; QString error; std::atomic_bool cancelled{true};
    require(!analysis.advance(frame, 1, &output, &error) && same(output, original), "uninitialized changed output");
    require(!analysis.initialize(frame, 0, {FrameMotionKind::region, {-1,0,.5,.5}}, &output, &error)
        && !analysis.initialize(frame, 0, {FrameMotionKind::region, {0,0,.01,.01}}, &output, &error)
        && !analysis.initialize(frame, 0, {static_cast<FrameMotionKind>(2), {}}, &output, &error)
        && !analysis.initialize(frame, 0, {FrameMotionKind::camera, {}}, &output, &error, &cancelled)
        && same(output, original), "invalid initialization changed output");
    require(analysis.initialize(frame, 20, {FrameMotionKind::camera, {}}, &output, &error), error); const auto initialized = output;
    require(!analysis.advance(frame, 22, &output, &error) && !analysis.advance(frame, 21, &output, &error, &cancelled)
        && !analysis.advance(frame.scaled(160, 90), 21, &output, &error)
        && same(output, initialized), "wrong order/cancelled request changed output");
    auto invalid = frame.copy(); invalid.setColorSpace(QColorSpace::DisplayP3);
    require(!analysis.advance(invalid, 21, &output, &error) && same(output, initialized), "P3 accepted");
    invalid = frame.copy(); reinterpret_cast<QRgba64*>(invalid.scanLine(0))[0].setAlpha(0);
    require(!analysis.advance(invalid, 21, &output, &error) && same(output, initialized), "hidden RGB accepted");
    require(analysis.advance(frame, 21, &output, &error) && output.located, "rejected request consumed previous frame");
    QImage blank(frame.size(), QImage::Format_RGBA64); blank.fill(Qt::gray); const auto prior = output;
    require(!analysis.initialize(blank, 30, {FrameMotionKind::camera, {}}, &output, &error)
        && !analysis.initialize(blank, 30, {FrameMotionKind::region, {.2,.2,.5,.5}}, &output, &error) && same(output, prior), "featureless seed accepted");
    require(analysis.advance(frame, 22, &output, &error) && output.located, "failed reinitialize destroyed valid session");
    std::cout << "PASS invalid region/order/size/color/alpha, textureless seeds, cancellation and state/output preservation\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication application(argc, argv); cv::setNumThreads(1);
    try { camera(); tracking(); guards(); return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
