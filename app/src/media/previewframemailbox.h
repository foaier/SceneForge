#pragma once
#include <QImage>
#include <QMutex>
#include <QMutexLocker>

namespace sceneforge::media {
struct PreviewFrameState {
    QImage image;
    qint64 positionTicks = 0;
    quint64 revision = 0;
    bool gap = false;
    qint64 videoFrame = -1;
};
// 只保留最新画面，慢界面不会积压整段解码帧；图像提供器和工作线程共用此邮箱。
class PreviewFrameMailbox final {
public:
    PreviewFrameState state() const { QMutexLocker lock(&m_mutex); return m_state; }
    void publish(const QImage& image, qint64 positionTicks, bool gap, qint64 videoFrame = -1) {
        QMutexLocker lock(&m_mutex);
        m_state.image = image; m_state.positionTicks = positionTicks; m_state.gap = gap; m_state.videoFrame = videoFrame; ++m_state.revision;
    }
    void clear() { publish({}, 0, false); }
private:
    mutable QMutex m_mutex;
    PreviewFrameState m_state;
};
}
