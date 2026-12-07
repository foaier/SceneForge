#pragma once
#include "sequencepreviewjob.h"
#include <QObject>
#include <QThread>
#include <QTimer>
#include <memory>

namespace sceneforge::project { class ProjectController; }
namespace sceneforge::media {
class SequencePreviewController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QVariantMap report READ report NOTIFY changed)
    Q_PROPERTY(quint64 frameRevision READ frameRevision NOTIFY frameChanged)
    Q_PROPERTY(bool frameAvailable READ frameAvailable NOTIFY frameChanged)
    Q_PROPERTY(double positionSeconds READ positionSeconds NOTIFY frameChanged)
    Q_PROPERTY(QVariantList activeSubtitles READ activeSubtitles NOTIFY frameChanged)
public:
    explicit SequencePreviewController(project::ProjectController* projects, QObject* parent = nullptr, SequencePreviewWorkers workers = {});
    ~SequencePreviewController() override;
    bool busy() const { return m_thread != nullptr; }
    QString status() const { return m_status; }
    QString message() const { return m_message; }
    QVariantMap report() const { return m_report; }
    quint64 frameRevision() const { return m_frame.revision; }
    bool frameAvailable() const { return !m_frame.image.isNull(); }
    double positionSeconds() const { return m_frame.positionTicks / 10000000.0; }
    QVariantList activeSubtitles() const;
    std::shared_ptr<PreviewFrameMailbox> frames() const { return m_frames; }
    Q_INVOKABLE QVariantMap plan(const QVariantMap& baseline, double firstFrame, double endFrame, int maximumDimension) const;
    Q_INVOKABLE bool start(const QVariantMap& baseline, double firstFrame, double endFrame, int maximumDimension, bool reuseCache = false);
    Q_INVOKABLE bool clearCache();
    Q_INVOKABLE void pause(bool paused);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void reset();
signals:
    void changed();
    void frameChanged();
    void phaseRequested(const QString& phase);
private:
    void contextChanged();
    void finish();
    void clearFrame();
    project::ProjectController* m_projects;
    SequencePreviewWorkers m_workers;
    QThread* m_thread = nullptr;
    QTimer m_refresh, m_timeout;
    std::shared_ptr<std::atomic_bool> m_cancelled, m_paused;
    std::shared_ptr<SequencePreviewResult> m_result;
    std::shared_ptr<PreviewFrameMailbox> m_frames = std::make_shared<PreviewFrameMailbox>();
    PreviewFrameState m_frame;
    QVariantMap m_baseline, m_report;
    QVariantMap m_subtitles;
    QString m_status = "idle", m_message;
    bool m_invalidated = false, m_timedOut = false;
};
} // 命名空间 sceneforge::media
