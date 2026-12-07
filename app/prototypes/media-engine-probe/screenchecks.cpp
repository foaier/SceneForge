#include "screenchecks.h"
#include <QCoreApplication>
#include <QGuiApplication>
#include <QDir>
#include <QThread>
#include <QTest>
#include <algorithm>
#include <iostream>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace sceneforge::probe {

ScreenChecks::ScreenChecks(ScreenController &controller, QQuickWindow &window, ScreenFrame &picture,
                           QString outputDirectory)
    : controller_(controller), window_(window), picture_(picture), output_(std::move(outputDirectory))
{
    require(QDir().mkpath(output_), "screen artifact directory unavailable");
    evidence_.insert(QStringLiteral("presentationPolicy"), qEnvironmentVariableIntValue("SCENEFORGE_PROBE_WINDOW_TIMER") == 1
        ? QStringLiteral("window-swap-interval-zero") : QStringLiteral("environment-default"));
    evidence_.insert(QStringLiteral("requireAllFrames"), qEnvironmentVariableIntValue("SCENEFORGE_PROBE_REQUIRE_ALL_FRAMES") == 1);
    evidence_.insert(QStringLiteral("requestedWindowSwapInterval"), window_.format().swapInterval());
    if (controller_.fourViews()) evidence_.insert(QStringLiteral("proxyIdentity"), controller_.sourceIdentity());
    connect(&window_, &QQuickWindow::frameSwapped, this, [&] { ++swapped_; }, Qt::DirectConnection);
    wait(QStringLiteral("window exposed"), [&] { return window_.isExposed(); });
    action([&] { click("play"); });
    wait(QStringLiteral("first moving picture"), [&] { return controller_.frame() >= 3; });
    action([&] { click("pause"); });
    wait(QStringLiteral("device pause acknowledgement"), [&] { return controller_.paused(); });
    action([&] {
        frozenFrame_ = picture_.frame();
        frozenSamples_ = controller_.statistics().played;
        evidence_.insert(QStringLiteral("initialPaintsBeforeAnyCapture"), qint64(picture_.paints()));
        evidence_.insert(QStringLiteral("initialSwapsBeforeAnyCapture"), qint64(swapped_.load()));
        checkPicture(QStringLiteral("pause"));
        delay_.start();
    });
    wait(QStringLiteral("paused picture remains frozen"), [&] { return delay_.elapsed() >= 250; });
    action([&] {
        require(picture_.frame() == frozenFrame_ && controller_.statistics().played == frozenSamples_,
                "paused rendered picture or device position changed");
        click("pause");
    });
    wait(QStringLiteral("resumed picture"), [&] { return controller_.frame() >= frozenFrame_ + 3; });
    action([&] {
        const auto before = controller_.statistics();
        // 故意阻塞 GUI；媒体线程应继续运行且覆盖未消费帧，而不是排队全部图像。
        QThread::msleep(250);
        const auto after = controller_.statistics();
        require(after.played > before.played && after.frame > before.frame
                    && after.overwritten > before.overwritten, "slow GUI stopped media or did not replace stale frames");
        caughtUpFrame_ = after.frame;
        overwritten_ = after.overwritten - before.overwritten;
    });
    wait(QStringLiteral("GUI catches latest picture"), [&] { return picture_.frame() >= caughtUpFrame_; });
    action([&] { oldGeneration_ = picture_.generation(); click("second"); });
    wait(QStringLiteral("forward seek paused"), [&] {
        return controller_.paused() && picture_.frame() == controller_.secondStart() + 2;
    });
    action([&] {
        require(picture_.generation() > oldGeneration_, "seek reused the old picture generation");
        checkPicture(QStringLiteral("second"));
        // 在旧设备完成退出前连续发起三个定位；最终只显示最后一次请求。
        controller_.seek(2);
        controller_.seek(controller_.secondStart() + 1);
        controller_.seek(controller_.firstEnd());
    });
    wait(QStringLiteral("last seek wins at blank interval"), [&] {
        return controller_.paused() && picture_.frame() == controller_.firstEnd();
    });
    action([&] { checkPicture(QStringLiteral("gap")); click("first"); });
    wait(QStringLiteral("backward seek paused"), [&] { return controller_.paused() && picture_.frame() == 1; });
    action([&] { checkPicture(QStringLiteral("back")); });
    if (controller_.fourViews()) {
        const bool initiallyProxy = controller_.usingProxy();
        for (int change = 0; change < 2; ++change) {
            const bool expectedProxy = change == 0 ? !initiallyProxy : initiallyProxy;
            action([&] { oldGeneration_ = picture_.generation(); click("proxy"); });
            wait(QStringLiteral("source replacement at the same paused frame"), [&, expectedProxy] {
                return controller_.usingProxy() == expectedProxy && controller_.paused() && picture_.frame() == 1
                    && picture_.generation() > oldGeneration_;
            });
            action([&, expectedProxy] {
                checkPicture(expectedProxy ? QStringLiteral("proxy") : QStringLiteral("original"));
            });
        }
    }
    action([&] { click("stop"); });
    wait(QStringLiteral("device cancelled"), [&] { return !controller_.busy(); });
    action([&] { checkPicture(QStringLiteral("stopped"), true); delay_.start(); });
    wait(QStringLiteral("no old image after cancellation"), [&] { return delay_.elapsed() >= 150; });
    action([&] {
        require(picture_.frame() == -1 && !controller_.busy(), "cancelled frame reappeared");
        normalPaintsBefore_ = picture_.paints();
        swapsBefore_ = swapped_.load();
        click("play");
    });
    wait(QStringLiteral("normal completion"), [&] { return !controller_.busy() && controller_.statistics().success; },
         static_cast<int>(qint64(controller_.endFrame()) * 1001000 / controller_.rate() + 10000));
    action([&] {
        const auto normalPaints = picture_.paints() - normalPaintsBefore_;
        const auto statistics = controller_.statistics();
        evidence_.insert(QStringLiteral("completePaintCallsBeforeCapture"), qint64(normalPaints));
        evidence_.insert(QStringLiteral("completeSequenceFrames"), controller_.endFrame());
        evidence_.insert(QStringLiteral("completePublishedFrames"), qint64(statistics.revision));
        evidence_.insert(QStringLiteral("completePlayedSamples"), statistics.played);
        evidence_.insert(QStringLiteral("completeSkippedFrames"), statistics.skippedFrames);
        evidence_.insert(QStringLiteral("maximumPublishedLagFrames"), statistics.maximumPublishedLagFrames);
        evidence_.insert(QStringLiteral("lastFrameAtAudioEnd"), statistics.lastFrameAtAudioEnd);
        evidence_.insert(QStringLiteral("publishedBeforeAudioEnd"), qint64(statistics.publishedBeforeAudioEnd));
        evidence_.insert(QStringLiteral("completionFrameWaitMilliseconds"), statistics.completionFrameWaitMilliseconds);
        evidence_.insert(QStringLiteral("maximumDecodedQueueFrames"), statistics.queue.maximumFrames);
        evidence_.insert(QStringLiteral("maximumDecodedQueueBytes"), statistics.queue.maximumBytes);
        evidence_.insert(QStringLiteral("videoDecodeMisses"), statistics.queue.misses);
        evidence_.insert(QStringLiteral("decodedFrames"), statistics.queue.decoded);
        evidence_.insert(QStringLiteral("videoTracks"), controller_.fourViews() ? 4 : 1);
        evidence_.insert(QStringLiteral("usingProxy"), controller_.usingProxy());
        const auto rendered = picture_.renderStatistics();
        const bool current = rendered.generation == picture_.generation();
        evidence_.insert(QStringLiteral("completeUniqueRenderedFrames"), current ? rendered.uniqueFrames : 0);
        evidence_.insert(QStringLiteral("completeFirstRenderedFrame"), current ? rendered.first : -1);
        evidence_.insert(QStringLiteral("completeLastRenderedFrame"), current ? rendered.last : -1);
        evidence_.insert(QStringLiteral("completeRenderFrameGaps"), current ? rendered.skipped : 0);
        evidence_.insert(QStringLiteral("completeWindowFrameSwaps"), qint64(swapped_.load() - swapsBefore_));
        const bool allFramesRendered = current && rendered.uniqueFrames == controller_.endFrame()
            && rendered.first == 0 && rendered.last == controller_.endFrame() - 1 && rendered.skipped == 0;
        evidence_.insert(QStringLiteral("allSequenceFramesRendered"), allFramesRendered);
        evidence_.insert(QStringLiteral("graphicsApi"), static_cast<int>(window_.rendererInterface()->graphicsApi()));
        require(statistics.queue.maximumFrames <= 8 && statistics.queue.maximumBytes <= 8 * 640 * 360 * 4,
                "screen decoder queue exceeded its bound");
        evidence_.insert(QStringLiteral("windowVisible"), window_.isVisible());
        evidence_.insert(QStringLiteral("windowExposed"), window_.isExposed());
        evidence_.insert(QStringLiteral("windowActive"), window_.isActive());
#ifdef Q_OS_WIN
        evidence_.insert(QStringLiteral("nativeWindowVisible"), bool(IsWindowVisible(reinterpret_cast<HWND>(window_.winId()))));
        evidence_.insert(QStringLiteral("nativeWindowMinimized"), bool(IsIconic(reinterpret_cast<HWND>(window_.winId()))));
#endif
        require(picture_.frame() == controller_.endFrame() - 1, "completion did not show final frame");
        require(normalPaints >= 5, "window did not render continuously before the explicit capture");
        if (evidence_.value(QStringLiteral("requireAllFrames")).toBool())
            require(allFramesRendered, "not all sequence frames reached the paint callback before capture");
        checkPicture(QStringLiteral("complete"));
        click("play");
    });
    wait(QStringLiteral("play before closing window"), [&] { return controller_.frame() >= 2; });
    action([&] { window_.close(); });
    wait(QStringLiteral("window close releases device"), [&] { return !controller_.busy(); });
    action([&] {
        require(controller_.statistics().cancelled && picture_.frame() == -1,
                "closing the window left playback or picture active");
        evidence_.insert(QStringLiteral("rateNumerator"), controller_.rate());
        evidence_.insert(QStringLiteral("rateDenominator"), 1001);
        evidence_.insert(QStringLiteral("devicePixelRatio"), window_.devicePixelRatio());
        evidence_.insert(QStringLiteral("platform"), QGuiApplication::platformName());
        evidence_.insert(QStringLiteral("graphicsApi"), static_cast<int>(window_.rendererInterface()->graphicsApi()));
        evidence_.insert(QStringLiteral("screenshots"), screenshots_);
        evidence_.insert(QStringLiteral("staleImagesReplacedDuringGuiStall"), qint64(overwritten_));
        evidence_.insert(QStringLiteral("paintCalls"), qint64(picture_.paints()));
        evidence_.insert(QStringLiteral("closedDeviceReleased"), true);
        completed_ = true;
        std::cout << "PASS Qt Quick screen rate=" << controller_.rate() << "/1001"
                  << " device_pixel_ratio=" << window_.devicePixelRatio()
                  << " renderer=" << static_cast<int>(window_.rendererInterface()->graphicsApi())
                  << " screenshots=" << screenshots_ << " stale_images_replaced=" << overwritten_
                  << " paint_calls=" << picture_.paints() << '\n';
        QCoreApplication::exit(0);
    });
    timer_.setInterval(10);
    connect(&timer_, &QTimer::timeout, this, &ScreenChecks::tick);
}

void ScreenChecks::action(std::function<void()> operation)
{
    steps_.push_back({QStringLiteral("action"), [operation = std::move(operation)] { operation(); return true; }});
}

void ScreenChecks::wait(QString name, std::function<bool()> predicate, int timeoutMilliseconds)
{
    steps_.push_back({std::move(name), std::move(predicate), timeoutMilliseconds});
}

void ScreenChecks::start()
{
    deadline_.start();
    timer_.start();
}

void ScreenChecks::tick()
{
    // QTest 点击可能处理事件，暂停本计时器避免步骤重入。
    timer_.stop();
    try {
        require(controller_.error().isEmpty(), "screen playback failed: " + controller_.error().toStdString());
        if (step_ == steps_.size()) return;
        require(deadline_.elapsed() < steps_[step_].timeoutMilliseconds,
                "screen step timed out: " + steps_[step_].name.toStdString());
        if (steps_[step_].operation()) { ++step_; deadline_.restart(); }
        if (step_ < steps_.size()) timer_.start();
    } catch (const std::exception &error) {
        std::cerr << "FAIL screen step=" << step_ << ": " << error.what() << '\n';
        evidence_.insert(QStringLiteral("failureStep"), qint64(step_));
        evidence_.insert(QStringLiteral("error"), QString::fromUtf8(error.what()));
        const auto statistics = controller_.statistics();
        evidence_.insert(QStringLiteral("failureFrame"), statistics.frame);
        evidence_.insert(QStringLiteral("failurePlayedSamples"), statistics.played);
        evidence_.insert(QStringLiteral("failureDecodedFrames"), statistics.queue.decoded);
        evidence_.insert(QStringLiteral("failureDecodeMisses"), statistics.queue.misses);
        controller_.stop();
        QCoreApplication::exit(1);
    }
}

void ScreenChecks::click(const char *name)
{
    auto *control = window_.findChild<QQuickItem *>(QString::fromLatin1(name));
    require(control && control->isVisible() && control->isEnabled(), "screen control unavailable");
    const auto center = control->mapToScene(QPointF(control->width() / 2, control->height() / 2)).toPoint();
    QTest::mouseClick(&window_, Qt::LeftButton, Qt::NoModifier, center);
}

void ScreenChecks::checkPicture(const QString &name, bool empty)
{
    const auto captured = window_.grabWindow();
    require(!captured.isNull(), "Qt Quick render capture failed");
    const int position = picture_.frame();
    require(position == controller_.frame() && (empty ? position == -1 : position >= 0),
            "rendered item and controller frame disagree");
    const int cyclePosition = empty ? -1 : position % controller_.cycleFrames();
    const bool gap = empty || (cyclePosition >= controller_.firstEnd() && cyclePosition < controller_.secondStart());
    const int marker = cyclePosition < controller_.firstEnd() ? 5 + cyclePosition
        : 128 + 9 + cyclePosition - controller_.secondStart();
    const double scaleX = double(captured.width()) / window_.width();
    const double scaleY = double(captured.height()) / window_.height();
    const int views = controller_.fourViews() ? 4 : 1;
    const int bits = controller_.fourViews() ? 10 : 8;
    const int sourceFrame = cyclePosition < controller_.firstEnd() ? 5 + cyclePosition
        : 9 + cyclePosition - controller_.secondStart();
    for (int view = 0; view < views; ++view)
        for (int bit = 0; bit < bits; ++bit) {
            const double x = controller_.fourViews() ? ((view % 2) + (bit + 0.5) / bits) / 2 : (bit + 0.5) / bits;
            const double y = controller_.fourViews() ? ((view / 2) + 0.5) / 2 : 0.5;
            const auto point = picture_.mapToScene(QPointF(x * picture_.width(), y * picture_.height()));
            const auto pixel = captured.pixelColor(qRound(point.x() * scaleX), qRound(point.y() * scaleY));
            const int level = (pixel.red() + pixel.green() + pixel.blue()) / 3;
            const int expected = controller_.fourViews() ? view * 128 + sourceFrame : marker;
            require(gap ? level <= 8 : (level > 128) == (((expected >> bit) & 1) != 0),
                    "rendered source/frame marker mismatch at=" + std::to_string(position)
                        + " view=" + std::to_string(view) + " bit=" + std::to_string(bit));
        }
    require(captured.save(output_ + QLatin1Char('/') + name + QStringLiteral(".png")), "screenshot write failed");
    ++screenshots_;
}

} // 命名空间 sceneforge::probe
