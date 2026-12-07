#include "screencontroller.h"
#include "proxycatalog.h"

namespace sceneforge::probe {

ScreenController::ScreenController(int numerator, int repeats, VideoSourceSet sources, std::shared_ptr<const ProxyCatalog> catalog)
    : layout_(numerator, repeats, sources)
{
    if (fourViews()) layout_.proxyCatalog = catalog ? std::move(catalog) : ProxyCatalog::read(QStringLiteral("fixtures/quad-proxy-catalog.json"));
    timer_.setTimerType(Qt::PreciseTimer);
    timer_.setInterval(8);
    connect(&timer_, &QTimer::timeout, this, &ScreenController::poll);
    timer_.start();
}
QJsonObject ScreenController::sourceIdentity() const
{ return layout_.proxyCatalog ? layout_.proxyCatalog->evidence() : QJsonObject{}; }

ScreenController::~ScreenController()
{
    timer_.stop();
    session_.reset();
}

void ScreenController::clearFrame()
{
    frame_ = -1;
    shownRevision_ = 0;
    if (item_) item_->display({}, -1, generation_);
}

void ScreenController::request(int frame, bool paused)
{
    if (frame < 0 || frame >= layout_.end) return;
    requestedFrame_ = frame;
    pending_ = std::pair{frame, paused};
    pauseRequested_ = paused;
    stopping_ = false;
    error_.clear();
    ++generation_;
    clearFrame();
    // 先隔离旧会话的画面，再取消设备；连续定位只保留最后一次请求。
    if (session_) session_->cancel();
    status_ = QStringLiteral("正在准备画面");
    poll();
}

void ScreenController::start() { request(0, false); }
void ScreenController::seek(int frame) { request(frame, true); }

void ScreenController::toggleProxy()
{
    if (!fourViews()) return;
    layout_.sourceSet = usingProxy() ? VideoSourceSet::QuadOriginal : VideoSourceSet::QuadProxy;
    // 原型在当前帧重建并暂停；来源切换复用定位的取消隔离，不能沿用旧图的像素。
    request(frame_ >= 0 ? frame_ : requestedFrame_, true);
}

void ScreenController::togglePause()
{
    if (!session_ || pending_ || stopping_) return;
    pauseRequested_ = !pauseRequested_;
    session_->pause(pauseRequested_);
    emit changed();
}

void ScreenController::stop()
{
    pending_.reset();
    requestedFrame_ = 0;
    stopping_ = true;
    pauseRequested_ = false;
    ++generation_;
    clearFrame();
    if (session_) session_->cancel();
    poll();
}

ScreenSnapshot ScreenController::statistics()
{
    return session_ ? session_->snapshot() : last_;
}

void ScreenController::poll()
{
    if (session_) {
        last_ = session_->snapshot(!pending_ && !stopping_);
        if (!last_.error.isEmpty()) {
            error_ = last_.error;
            pending_.reset();
            clearFrame();
        }
        if (!pending_ && !stopping_ && error_.isEmpty() && last_.revision != shownRevision_) {
            shownRevision_ = last_.revision;
            frame_ = last_.frame;
            if (item_) item_->display(last_.image, frame_, generation_);
        }
        if (last_.finished) session_.reset();
    }
    if (!session_ && pending_ && error_.isEmpty()) {
        const auto request = *pending_;
        pending_.reset();
        last_ = {};
        try {
            session_ = std::make_unique<ScreenSession>(layout_, request.first, request.second);
        } catch (const std::exception &error) {
            error_ = QStringLiteral("无法创建播放会话：") + QString::fromUtf8(error.what());
        }
    }
    if (!error_.isEmpty()) status_ = QStringLiteral("失败：") + error_;
    else if (pending_) status_ = QStringLiteral("正在定位，旧画面已清除");
    else if (stopping_) status_ = session_ ? QStringLiteral("正在停止") : QStringLiteral("已停止");
    else if (!session_ && last_.success) status_ = QStringLiteral("播放完成");
    else if (session_) status_ = pauseRequested_
        ? (paused() ? QStringLiteral("已暂停") : QStringLiteral("正在暂停")) : QStringLiteral("播放中");
    emit changed();
}

} // 命名空间 sceneforge::probe
