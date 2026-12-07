#pragma once

#include "screencontroller.h"
#include <QElapsedTimer>
#include <QQuickWindow>
#include <QJsonObject>
#include <functional>
#include <vector>

namespace sceneforge::probe {

class ScreenChecks final : public QObject {
public:
    ScreenChecks(ScreenController &controller, QQuickWindow &window, ScreenFrame &picture,
                 QString outputDirectory);
    void start();
    bool completed() const noexcept { return completed_; }
    QJsonObject evidence() const { return evidence_; }

private:
    void tick();
    void action(std::function<void()> operation);
    void wait(QString name, std::function<bool()> predicate, int timeoutMilliseconds = 10000);
    void click(const char *name);
    void checkPicture(const QString &name, bool empty = false);
    ScreenController &controller_;
    QQuickWindow &window_;
    ScreenFrame &picture_;
    QString output_;
    struct Step { QString name; std::function<bool()> operation; int timeoutMilliseconds = 10000; };
    std::vector<Step> steps_;
    QTimer timer_;
    QElapsedTimer deadline_;
    QElapsedTimer delay_;
    std::size_t step_ = 0;
    int frozenFrame_ = -1;
    qint64 frozenSamples_ = 0;
    int caughtUpFrame_ = -1;
    quint64 oldGeneration_ = 0;
    quint64 overwritten_ = 0;
    quint64 normalPaintsBefore_ = 0;
    std::atomic<quint64> swapped_{0};
    quint64 swapsBefore_ = 0;
    int screenshots_ = 0;
    bool completed_ = false;
    QJsonObject evidence_;
};

} // 命名空间 sceneforge::probe
