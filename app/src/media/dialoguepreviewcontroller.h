#pragma once
#include "dialoguepreviewjob.h"
#include <QObject>
#include <QThread>
#include <QTimer>
#include <memory>

namespace sceneforge::project { class ProjectController; }
namespace sceneforge::media {
class DialoguePreviewController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QVariantMap report READ report NOTIFY changed)
    Q_PROPERTY(quint64 frameRevision READ frameRevision NOTIFY frameChanged)
    Q_PROPERTY(bool frameAvailable READ frameAvailable NOTIFY frameChanged)
    Q_PROPERTY(bool frameGap READ frameGap NOTIFY frameChanged)
    Q_PROPERTY(double positionSeconds READ positionSeconds NOTIFY frameChanged)
public:
    explicit DialoguePreviewController(project::ProjectController* projects, QObject* parent = nullptr);
    ~DialoguePreviewController() override;
    bool busy() const { return m_thread != nullptr; }
    QString status() const { return m_status; }
    QString message() const { return m_message; }
    QVariantMap report() const { return m_report; }
    quint64 frameRevision() const { return m_frame.revision; }
    bool frameAvailable() const { return !m_frame.image.isNull(); }
    bool frameGap() const { return m_frame.gap; }
    double positionSeconds() const { return m_frame.positionTicks / 10000000.0; }
    std::shared_ptr<PreviewFrameMailbox> frames() const { return m_frames; }
    Q_INVOKABLE QVariantMap context(const QString& lineId, const QString& candidateId) const;
    Q_INVOKABLE bool start(const QString& lineId, const QString& candidateId, bool explicitlyConfirmed);
    Q_INVOKABLE QVariantMap subtitleContext(const QString& trackId, const QString& segmentId) const;
    Q_INVOKABLE bool startSubtitle(const QVariantMap& baseline, const QString& videoId, bool explicitlyConfirmed);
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
    bool fail(const QString& error);
    bool launch(const DialogueMediaCheckInput& input, const QVariantMap& cue, const QVariantMap& baseline);
    QVariantMap currentContext() const;
    project::ProjectController* m_projects;
    QTimer m_timeout, m_refresh;
    QThread* m_thread = nullptr;
    std::shared_ptr<std::atomic_bool> m_cancelled;
    std::shared_ptr<DialoguePreviewResult> m_result;
    std::shared_ptr<PreviewFrameMailbox> m_frames = std::make_shared<PreviewFrameMailbox>();
    PreviewFrameState m_frame;
    QVariantMap m_baseline, m_report;
    QString m_lineId, m_candidateId, m_message, m_status = QStringLiteral("idle");
    bool m_invalidated = false, m_timedOut = false;
};
}
