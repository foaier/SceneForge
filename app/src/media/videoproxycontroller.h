#pragma once
#include "videoproxyworkflow.h"
#include "videoproxycleanup.h"
#include <QObject>
#include <QThread>
#include <QUrl>

namespace sceneforge::project { class ProjectController; }
namespace sceneforge::media {
class VideoProxyController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QVariantMap report READ report NOTIFY changed)
    Q_PROPERTY(QVariantList streams READ streams NOTIFY changed)
public:
    explicit VideoProxyController(project::ProjectController* projects, QObject* parent = nullptr, QString worker = {});
    ~VideoProxyController() override;
    bool busy() const { return m_thread != nullptr; }
    QString status() const { return m_status; }
    QString message() const { return m_message; }
    QVariantMap report() const { return m_report; }
    QVariantList streams() const { return m_streams; }
    Q_INVOKABLE QVariantList assets(const QVariantMap& baseline) const;
    Q_INVOKABLE bool inspect(const QVariantMap& baseline, const QString& assetId, int streamIndex, int maximumDimension);
    Q_INVOKABLE bool generate(bool confirmed);
    Q_INVOKABLE bool reconnect(const QUrl& file, bool confirmed);
    Q_INVOKABLE bool inspectCleanup(const QVariantMap& baseline);
    Q_INVOKABLE bool clean(bool confirmed);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void reset();
signals:
    void changed();
private:
    bool startWrite(const QString& reconnectPath, bool confirmed);
    bool fail(const QString& message);
    void invalidate();
    void finish();
    project::ProjectController* m_projects;
    QString m_worker, m_status = "idle", m_message;
    QVariantMap m_baseline, m_report;
    QVariantList m_streams;
    project::MediaAssetDraft m_asset;
    VideoProxyReview m_review;
    VideoProxyCleanupPlan m_cleanup;
    QThread* m_thread = nullptr;
    bool m_invalidated = false, m_discarded = false;
    std::shared_ptr<std::atomic_bool> m_cancelled;
    struct Result {
        bool success = false, published = false, cleanup = false, cleanupWrite = false;
        VideoProxyReview review;
        VideoProxyCleanupPlan cleanupPlan;
        VideoProxyCleanupResult cleanupResult;
        QString error;
    };
    std::shared_ptr<Result> m_result;
};
} // 命名空间 sceneforge::media
