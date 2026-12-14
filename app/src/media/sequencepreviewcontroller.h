#pragma once
#include "sequencepreviewjob.h"
#include "displayscopescontroller.h"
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
    Q_PROPERTY(qint64 positionFrame READ positionFrame NOTIFY frameChanged)
    Q_PROPERTY(QVariantList activeSubtitles READ activeSubtitles NOTIFY frameChanged)
    Q_PROPERTY(QObject* scopes READ scopesObject CONSTANT)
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
    qint64 positionFrame() const { return m_frame.videoFrame; }
    QVariantList activeSubtitles() const;
    std::shared_ptr<PreviewFrameMailbox> frames() const { return m_frames; }
    QObject* scopesObject() { return &m_scopes; }
    DisplayScopesController* scopes() { return &m_scopes; }
    Q_INVOKABLE QVariantMap plan(const QVariantMap& baseline, double firstFrame, double endFrame, int maximumDimension, const QString& multicamGroupId = {}) const;
    Q_INVOKABLE bool start(const QVariantMap& baseline, double firstFrame, double endFrame, int maximumDimension,
        bool reuseCache = false, bool useVideoProxies = false, const QString& multicamGroupId = {}, bool bypassAudioEffects = false);
    Q_INVOKABLE bool confirmLimited(const QString& digest, bool accepted);
    Q_INVOKABLE bool setFindingReview(const QString& findingId, const QString& status, const QString& reason = {});
    Q_INVOKABLE bool setFindingReviewForVersion(const QVariantMap& baseline, const QString& findingId,
        const QString& status, const QString& reason = {});
    Q_INVOKABLE bool clearCache();
    Q_INVOKABLE void pause(bool paused);
    Q_INVOKABLE bool seekFrame(double frame);
    Q_INVOKABLE bool stepFrame(int direction);
    Q_INVOKABLE void setLoop(bool enabled);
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
    bool applyFindingReviewStatuses();
    bool startWithConsent(const QVariantMap& baseline, double firstFrame, double endFrame, int maximumDimension, bool reuseCache,
        const QString& consent, bool useVideoProxies, const QString& multicamGroupId, bool bypassAudioEffects);
    project::ProjectController* m_projects;
    SequencePreviewWorkers m_workers;
    QThread* m_thread = nullptr;
    QTimer m_refresh, m_timeout;
    std::shared_ptr<std::atomic_bool> m_cancelled, m_paused;
    std::shared_ptr<SequencePreviewNavigation> m_navigation;
    qint64 m_firstFrame = 0, m_endFrame = 0;
    int m_maximumDimension = 0;
    bool m_reuseCache = false;
    bool m_useVideoProxies = false;
    bool m_bypassAudioEffects = false;
    QString m_multicamGroupId;
    qint64 m_requestedFrame = -1;
    bool m_loop = false;
    std::shared_ptr<SequencePreviewResult> m_result;
    std::shared_ptr<PreviewFrameMailbox> m_frames = std::make_shared<PreviewFrameMailbox>();
    PreviewFrameState m_frame;
    DisplayScopesController m_scopes;
    QVariantMap m_baseline, m_report;
    QVariantMap m_subtitles;
    QString m_status = "idle", m_message;
    bool m_invalidated = false, m_timedOut = false;
};
} // 命名空间 sceneforge::media
