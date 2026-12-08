#pragma once
#include "previewframemailbox.h"
#include "displayscopesplot.h"
#include <QObject>
#include <QThread>
#include <atomic>
#include <memory>

namespace sceneforge::media {
// 三幅图共用一次修订，图像提供器不得把不同分析批次拼成同一结果。
class DisplayScopesMailbox final {
public:
    void clear();
    void publish(quint64 revision, const QImage& frame, const DisplayScopesPlots& plots);
    QImage image(quint64 revision, const QString& kind) const;
private:
    mutable QMutex m_mutex;
    quint64 m_revision = 0;
    QImage m_frame;
    DisplayScopesPlots m_plots;
};
class DisplayScopesController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY changed)
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(quint64 revision READ revision NOTIFY changed)
    Q_PROPERTY(qint64 frameNumber READ frameNumber NOTIFY changed)
    Q_PROPERTY(qulonglong pixels READ pixels NOTIFY changed)
public:
    explicit DisplayScopesController(QObject* parent = nullptr);
    ~DisplayScopesController() override;
    bool enabled() const { return m_enabled; }
    bool ready() const { return m_ready; }
    QString message() const { return m_message; }
    quint64 revision() const { return m_revision; }
    qint64 frameNumber() const { return m_frame.videoFrame; }
    qulonglong pixels() const { return m_pixels; }
    void setEnabled(bool enabled);
    void setFrame(const PreviewFrameState& frame);
    std::shared_ptr<DisplayScopesMailbox> images() const { return m_images; }
signals:
    void changed();
private:
    void invalidate();
    void start();
    void finish();
    struct Result;
    bool m_enabled = false, m_ready = false;
    quint64 m_revision = 0;
    qulonglong m_pixels = 0;
    QString m_message;
    PreviewFrameState m_frame;
    QThread* m_thread = nullptr;
    std::shared_ptr<std::atomic_bool> m_cancelled;
    std::shared_ptr<Result> m_result;
    std::shared_ptr<DisplayScopesMailbox> m_images = std::make_shared<DisplayScopesMailbox>();
};
}
