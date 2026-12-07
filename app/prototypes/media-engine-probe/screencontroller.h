#pragma once

#include "screenframe.h"
#include "screensession.h"
#include <QPointer>
#include <QTimer>
#include <QJsonObject>
#include <optional>

namespace sceneforge::probe {

class ScreenController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool pauseRequested READ pauseRequested NOTIFY changed)
    Q_PROPERTY(bool paused READ paused NOTIFY changed)
    Q_PROPERTY(int frame READ frame NOTIFY changed)
    Q_PROPERTY(int firstEnd READ firstEnd CONSTANT)
    Q_PROPERTY(int secondStart READ secondStart CONSTANT)
    Q_PROPERTY(int endFrame READ endFrame CONSTANT)
    Q_PROPERTY(int rate READ rate CONSTANT)
    Q_PROPERTY(bool fourViews READ fourViews CONSTANT)
    Q_PROPERTY(bool usingProxy READ usingProxy NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
public:
    explicit ScreenController(int numerator, int repeats = 1, VideoSourceSet sources = VideoSourceSet::Single,
                              std::shared_ptr<const ProxyCatalog> catalog = {});
    ~ScreenController() override;
    void attach(ScreenFrame *item) { item_ = item; }
    bool busy() const noexcept { return session_ != nullptr; }
    bool pauseRequested() const noexcept { return pauseRequested_; }
    bool paused() const noexcept { return last_.paused && !pending_ && !stopping_; }
    int frame() const noexcept { return frame_; }
    int firstEnd() const noexcept { return layout_.firstEnd; }
    int secondStart() const noexcept { return layout_.secondStart; }
    int endFrame() const noexcept { return layout_.end; }
    int rate() const noexcept { return layout_.rate; }
    int cycleFrames() const noexcept { return layout_.cycleEnd; }
    bool fourViews() const noexcept { return layout_.sourceSet != VideoSourceSet::Single; }
    bool usingProxy() const noexcept { return layout_.sourceSet == VideoSourceSet::QuadProxy; }
    QString status() const { return status_; }
    QString error() const { return error_; }
    ScreenSnapshot statistics();
    QJsonObject sourceIdentity() const;
    Q_INVOKABLE void start();
    Q_INVOKABLE void togglePause();
    Q_INVOKABLE void seek(int frame);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void toggleProxy();

signals:
    void changed();

private:
    void request(int frame, bool paused);
    void poll();
    void clearFrame();
    PlaybackLayout layout_;
    QPointer<ScreenFrame> item_;
    QTimer timer_;
    std::unique_ptr<ScreenSession> session_;
    std::optional<std::pair<int, bool>> pending_;
    ScreenSnapshot last_;
    bool pauseRequested_ = false;
    bool stopping_ = false;
    int frame_ = -1;
    int requestedFrame_ = 0;
    quint64 generation_ = 0;
    quint64 shownRevision_ = 0;
    QString status_ = QStringLiteral("就绪");
    QString error_;
};

} // 命名空间 sceneforge::probe
