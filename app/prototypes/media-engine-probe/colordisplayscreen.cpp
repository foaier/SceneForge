#include "probechecks.h"
#include "screenframe.h"

#include <QColorSpace>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQuickWindow>
#include <QSurfaceFormat>
#include <QTest>
#include <QElapsedTimer>

#include <algorithm>
#include <cstdlib>
#include <iostream>

namespace {

void verify(const QString &directory, const QString &destination)
{
    using namespace sceneforge::probe;
    QQuickWindow window;
    auto format = window.format();
    format.setSwapInterval(0);
    format.setColorSpace(QColorSpace::SRgb);
    window.setFormat(format);
    window.resize(400, 260);
    window.setColor(QColor(30, 30, 30));
    ScreenFrame picture(window.contentItem());
    picture.setX(40);
    picture.setY(40);
    picture.setWidth(320);
    picture.setHeight(180);
    window.show();
    require(QTest::qWaitForWindowExposed(&window, 5000), "color window not exposed");
    QJsonArray captures;
    quint64 generation = 0;
    for (const auto &scenario : {"sdr", "pq", "hlg", "sequence", "blend"}) {
        QFile file(QDir(directory).filePath(QString::fromUtf8(scenario) + "-sequential.rgba64"));
        require(file.open(QIODevice::ReadOnly) && file.size() == 12 * 320 * 180 * 8,
                "verified display pixels missing");
        const QByteArray data = file.readAll();
        ++generation;
        for (int frame = 0; frame < 12; ++frame) {
            const auto *bytes = reinterpret_cast<const uchar *>(data.constData() + frame * 320 * 180 * 8);
            QImage wide(bytes, 320, 180, 320 * 8, QImage::Format_RGBA64);
            wide.setColorSpace(QColorSpace::SRgb);
            QImage image = wide.convertToFormat(QImage::Format_RGBA8888);
            require(image.colorSpace() == QColorSpace::SRgb, "QImage lost its display color space");
            const auto paints = picture.paints();
            picture.display(image, frame, generation);
            QElapsedTimer timer;
            timer.start();
            while (picture.paints() <= paints && timer.elapsed() < 2000)
                QTest::qWait(10);
            require(picture.paints() > paints && picture.renderStatistics().last == frame,
                    "picture did not paint before capture");
            const QImage capture = window.grabWindow();
            require(!capture.isNull(), "window capture unavailable");
            const double scale = window.devicePixelRatio();
            require(capture.width() == qRound(400 * scale) && capture.height() == qRound(260 * scale),
                    "captured window scale/dimensions changed");
            int maximum = 0;
            for (int row = 0; row < 3; ++row) {
                for (int column = 0; column < 8; ++column) {
                    const int x = 20 + column * 40;
                    const int y = 30 + row * 60;
                    const QColor expected = image.pixelColor(x, y);
                    const QColor actual = capture.pixelColor(qRound((40 + x) * scale), qRound((40 + y) * scale));
                    maximum = std::max({maximum, std::abs(actual.red() - expected.red()),
                        std::abs(actual.green() - expected.green()), std::abs(actual.blue() - expected.blue())});
                }
            }
            require(maximum <= 1, "rendered color patches differ from converted pixels");
            if (frame == 0 || frame == 5 || frame == 11) {
                const QString name = QString("%1-%2.png").arg(QString::fromUtf8(scenario)).arg(frame);
                require(capture.save(QDir(destination).filePath(name)), "color capture write failed");
            }
            captures.append(QJsonObject{{"scenario", scenario}, {"frame", frame}, {"maxError8Bit", maximum},
                {"scale", scale}, {"paintBeforeCapture", true}});
        }
    }
    const auto paints = picture.paints();
    picture.display({}, -1, ++generation);
    QElapsedTimer clearTimer;
    clearTimer.start();
    while (picture.paints() <= paints && clearTimer.elapsed() < 2000)
        QTest::qWait(10);
    require(picture.paints() > paints, "stopped display did not clear");
    const QImage cleared = window.grabWindow();
    require(!cleared.isNull() && cleared.pixelColor(qRound(200 * window.devicePixelRatio()),
        qRound(130 * window.devicePixelRatio())).rgb() == QColor(Qt::black).rgb(), "old color picture remained after clearing");
    window.close();
    QTest::qWait(25);
    require(!window.isVisible(), "color preview did not close");
    QFile report(QDir(destination).filePath("result.json"));
    const QByteArray bytes = QJsonDocument(QJsonObject{{"status", "passed"}, {"captures", captures},
        {"presentation", "Qt Quick single-window swap interval 0; sRGB surface; RGBA8 QImage"},
        {"scope", "precomputed verified frames; no audio, real-time decode or physical display calibration"},
        {"cleared", true}, {"closed", true}}).toJson();
    require(report.open(QIODevice::WriteOnly | QIODevice::NewOnly)
                && report.write(bytes) == bytes.size() && report.flush(), "color window receipt failed");
}

} // 匿名命名空间

int main(int argc, char **argv)
{
    QGuiApplication application(argc, argv);
    const auto args = application.arguments();
    if (args.size() != 3)
        return 2;
    try {
        sceneforge::probe::require(QDir(args[2]).exists(), "capture directory missing");
        verify(args[1], args[2]);
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
