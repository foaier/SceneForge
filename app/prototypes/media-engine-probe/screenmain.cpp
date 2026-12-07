#include "screenchecks.h"
#include "screenqueuechecks.h"
#include "proxycatalogchecks.h"
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QFont>
#include <QFontDatabase>
#include <QDir>
#include <QRawFont>
#include <QJsonDocument>
#include <QSaveFile>
#include <QDateTime>
#include <QUuid>
#include <QSurfaceFormat>
#include <cstdlib>
#include <iostream>

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    const auto arguments = app.arguments();
    const bool queueChecking = arguments.size() == 2 && arguments[1] == QStringLiteral("--queue-check");
    const bool proxyChecking = arguments.size() == 2 && arguments[1] == QStringLiteral("--proxy-identity-check");
    const QString mode = arguments.value(1);
    const bool quadChecking = arguments.size() == 4 && (mode == QStringLiteral("--quad-check")
        || mode == QStringLiteral("--proxy-check") || mode == QStringLiteral("--quad-long-check")
        || mode == QStringLiteral("--proxy-long-check"));
    const bool longCheck = arguments.size() == 4 && (mode == QStringLiteral("--long-check")
        || mode == QStringLiteral("--quad-long-check") || mode == QStringLiteral("--proxy-long-check"));
    const bool checking = longCheck || quadChecking || (arguments.size() == 4 && mode == QStringLiteral("--check"));
    const int rate = checking ? arguments[2].toInt() : 30000;
    if (rate != 24000 && rate != 30000 && rate != 60000) return 2;
    if (quadChecking && rate != 60000) return 2;
    int result = 1;
    QJsonObject evidence;
    const QString runId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto saveEvidence = [&] {
        QSaveFile output(QDir(arguments[3]).filePath(QStringLiteral("result.json")));
        const auto json = QJsonDocument(evidence).toJson();
        return output.open(QIODevice::WriteOnly) && output.write(json) == json.size() && output.commit();
    };
    try {
        if (checking) {
            sceneforge::probe::require(QDir().mkpath(arguments[3]), "screen artifact directory unavailable");
            evidence = {{QStringLiteral("runId"), runId}, {QStringLiteral("passed"), false},
                        {QStringLiteral("status"), QStringLiteral("running")}};
            // 运行前覆盖旧成功记录；异常退出只能留下 running，不能误读上一次结果。
            sceneforge::probe::require(saveEvidence(), "screen start record failed");
        }
        // offscreen 平台不会自动枚举 Windows 字体；仅在本进程加载现有中文字体，不安装/复制字体。
        const auto fontPath = QDir(qEnvironmentVariable("WINDIR")).filePath(QStringLiteral("Fonts/msyh.ttc"));
        const int fontId = QFontDatabase::addApplicationFont(fontPath);
        const auto families = QFontDatabase::applicationFontFamilies(fontId);
        sceneforge::probe::require(fontId >= 0 && !families.isEmpty(), "existing Windows Chinese font unavailable");
        app.setFont(QFont(families.first()));
        sceneforge::probe::require(QRawFont::fromFont(app.font()).supportsCharacter(uint(U'镜')),
                                  "screen font has no Chinese glyphs");
        std::unique_ptr<Mlt::Repository> repository(Mlt::Factory::init(std::getenv("MLT_REPOSITORY")));
        sceneforge::probe::require(repository != nullptr, "MLT screen factory initialization failed");
        if (queueChecking || proxyChecking) {
            if (proxyChecking) sceneforge::probe::checkProxyCatalog();
            else sceneforge::probe::checkScreenQueue();
            result = 0;
        } else {
            using sceneforge::probe::VideoSourceSet;
            const auto sources = !quadChecking ? VideoSourceSet::Single
                : mode.startsWith(QStringLiteral("--proxy")) ? VideoSourceSet::QuadProxy : VideoSourceSet::QuadOriginal;
            sceneforge::probe::ScreenController controller(rate, longCheck ? 30 : 1, sources);
            qmlRegisterType<sceneforge::probe::ScreenFrame>("SceneForge.Probe", 1, 0, "ScreenFrame");
            bool qmlWarning = false;
            QQmlApplicationEngine engine;
            const bool windowTimer = qEnvironmentVariableIntValue("SCENEFORGE_PROBE_WINDOW_TIMER") == 1;
            if (windowTimer) engine.setInitialProperties({{QStringLiteral("visible"), false}});
            QObject::connect(&engine, &QQmlApplicationEngine::warnings, &app,
                             [&](const QList<QQmlError> &) { qmlWarning = true; });
            engine.rootContext()->setContextProperty(QStringLiteral("playback"), &controller);
            engine.load(QUrl(QStringLiteral("qrc:/ScreenPreview.qml")));
            sceneforge::probe::require(!engine.rootObjects().isEmpty(), "screen QML did not load");
            auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
            sceneforge::probe::require(window != nullptr, "screen root is not a window");
            if (windowTimer) {
                // 在创建该窗口的交换链前设置公开接口；不改变全局 Qt 配置或其他窗口。
                auto format = window->format();
                format.setSwapInterval(0);
                window->setFormat(format);
                window->show();
            }
            auto *picture = window->findChild<sceneforge::probe::ScreenFrame *>(QStringLiteral("picture"));
            sceneforge::probe::require(picture != nullptr, "screen picture item missing");
            controller.attach(picture);
            std::unique_ptr<sceneforge::probe::ScreenChecks> checks;
            if (checking) {
                if (QGuiApplication::platformName() == QStringLiteral("windows")) {
                    // 原型检查期间避免窗口被遮挡而停止呈现；结束即关闭，不改变用户系统设置。
                    window->setFlag(Qt::WindowStaysOnTopHint, true);
                    window->show();
                    window->raise();
                    window->requestActivate();
                }
                checks = std::make_unique<sceneforge::probe::ScreenChecks>(controller, *window, *picture, arguments[3]);
                checks->start();
            } else {
                QObject::connect(window, &QWindow::visibleChanged, &app, [&](bool visible) {
                    if (!visible) app.quit();
                });
            }
            result = app.exec();
            if (checking) {
                if (!checks->completed()) {
                    std::cerr << "FAIL screen scenario did not reach its completion check\n";
                    result = 1;
                }
                evidence = checks->evidence();
            }
            if (qmlWarning) { std::cerr << "FAIL QML warnings during screen verification\n"; result = 1; }
        }
    } catch (const std::exception &error) {
        std::cerr << "FAIL screen startup: " << error.what() << '\n';
        evidence.insert(QStringLiteral("error"), QString::fromUtf8(error.what()));
        result = 1;
    }
    Mlt::Factory::close();
    if (checking) {
        evidence.insert(QStringLiteral("runId"), runId);
        evidence.insert(QStringLiteral("finishedUtc"), QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
        evidence.insert(QStringLiteral("passed"), result == 0);
        evidence.insert(QStringLiteral("status"), result == 0 ? QStringLiteral("passed") : QStringLiteral("failed"));
        if (!saveEvidence()) { std::cerr << "FAIL screen final result record failed\n"; result = 1; }
    }
    return result;
}
