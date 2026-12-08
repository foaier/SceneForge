#include "../src/media/displayscopescontroller.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QColorSpace>
#include <iostream>
#include <source_location>
#include <stdexcept>

using namespace sceneforge::media;
namespace {
void require(bool ok, const QString& text, std::source_location at = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(at.line()) + ": " + text).toStdString()); }
void waitReady(DisplayScopesController& controller)
{
    QElapsedTimer timer; timer.start();
    while (!controller.ready() && timer.elapsed() < 5000) { QCoreApplication::processEvents(); QThread::msleep(1); }
    require(controller.ready(), controller.message());
}
void workflow()
{
    DisplayScopesController controller;
    QImage dark(256, 64, QImage::Format_RGBA64); dark.fill(Qt::black);
    controller.setFrame({dark, 0, 1, false, 0}); require(!controller.ready(), "disabled analysis ran");
    controller.setEnabled(true); waitReady(controller); const auto revision = controller.revision();
    const auto images = controller.images(); const auto oldHistogram = images->image(revision, "histogram");
    require(controller.pixels() == 16384 && !oldHistogram.isNull() && images->image(revision, "frame") == dark, "wrong source frame/count");
    require(controller.message().contains("0–0") && controller.message().contains("0 级像素 100.00%"), "dark distribution inaccessible");
    auto waveform = images->image(revision, "waveform");
    require(waveform.pixelColor(128, 255).green() == 255 && waveform.pixelColor(128, 0).green() < 100, "black waveform inverted");
    QImage white(256, 64, QImage::Format_RGBA64); white.fill(Qt::white);
    for (quint64 r = 2; r <= 10; ++r) {
        controller.setFrame({dark, qint64(r), r, false, 0});
        require(controller.ready() && controller.revision() == revision && images->image(revision, "histogram") == oldHistogram,
            "same displayed image republished by clock invalidated analysis");
    }
    controller.setFrame({white, 100, 11, false, 1});
    require(!controller.ready() && images->image(revision, "frame").isNull(), "old frame visible as current");
    waitReady(controller); waveform = images->image(controller.revision(), "waveform");
    require(controller.message().contains("255–255") && controller.message().contains("255 级像素 100.00%"), "white distribution inaccessible");
    require(controller.frameNumber() == 1 && waveform.pixelColor(128, 0).green() == 255 && waveform.pixelColor(128, 255).green() < 100
        && images->image(controller.revision(), "histogram") != oldHistogram, "new picture did not move both scopes");
    // 不处理事件时连续提交：第一项仍在工作，等待队列必须最终只留下最新身份。
    for (quint64 r = 12; r <= 20; ++r) controller.setFrame({r % 2 ? dark : white, qint64(r * 100), r, false, qint64(r)});
    waitReady(controller); require(controller.frameNumber() == 20 && images->image(controller.revision(), "frame") == white, "stale worker result published");
    controller.setFrame({dark, 3000, 21, false, 21}); controller.setFrame({{}, 0, 22, false, -1});
    QElapsedTimer timer; timer.start(); while (timer.elapsed() < 100) { QCoreApplication::processEvents(); QThread::msleep(1); }
    require(!controller.ready() && controller.pixels() == 0 && images->image(controller.revision(), "histogram").isNull(), "cleared frame resurrected");
    controller.setFrame({dark, 0, 23, false, 23}); controller.setEnabled(false);
    require(!controller.ready() && images->image(controller.revision(), "frame").isNull(), "disabled result retained");
    controller.setEnabled(true); waitReady(controller);
    white.setColorSpace(QColorSpace::SRgbLinear); controller.setFrame({white, 0, 24, false, 24});
    timer.restart(); while (controller.message().contains("正在") && timer.elapsed() < 5000) { QCoreApplication::processEvents(); QThread::msleep(1); }
    require(!controller.ready() && controller.message().contains("sRGB"), "non-display frame silently analyzed");
    QImage tooWide(8193, 1, QImage::Format_RGB32); tooWide.fill(Qt::black);
    controller.setFrame({tooWide, 0, 25, false, 25});
    timer.restart(); while (controller.message().contains("正在") && timer.elapsed() < 5000) { QCoreApplication::processEvents(); QThread::msleep(1); }
    require(!controller.ready() && controller.message().contains("上限"), "oversized preview converted before refusal");
    std::cout << "PASS both plots update from one frame, latest-only work, revision guards, clear/disable/re-enable and invalid color\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    try { workflow(); return 0; } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
