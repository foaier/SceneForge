#pragma once
#include "mediaextractworker.h"
#include <QObject>
#include <QThread>
#include <QUrl>
#include <memory>

namespace sceneforge::project { class ProjectController; }
namespace sceneforge::media {
class MediaExtractionController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QString kind READ kind NOTIFY changed)
    Q_PROPERTY(QUrl outputUrl READ outputUrl NOTIFY changed)
public:
    explicit MediaExtractionController(project::ProjectController* projects, QObject* parent = nullptr, QString workerPath = {});
    ~MediaExtractionController() override;
    bool busy() const { return m_thread != nullptr; }
    QString status() const { return m_status; }
    QString message() const { return m_message; }
    QString kind() const { return m_kind; }
    QUrl outputUrl() const { return m_output; }
    Q_INVOKABLE bool extractFrame(const QVariantMap& baseline, const QString& assetId, int streamIndex, qint64 frameIndex, const QUrl& destination);
    Q_INVOKABLE bool extractAudio(const QVariantMap& baseline, const QString& assetId, int streamIndex, const QUrl& destination);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void reset();
signals:
    void changed();
private:
    bool start(const QVariantMap& baseline, const QString& assetId, int streamIndex, const QUrl& destination, qint64 frameIndex, bool frame);
    void finish();
    project::ProjectController* m_projects;
    QString m_worker, m_status = "idle", m_message, m_kind;
    QUrl m_output;
    QThread* m_thread = nullptr;
    std::shared_ptr<std::atomic_bool> m_cancelled;
    std::shared_ptr<QString> m_error;
    std::shared_ptr<MediaExtractionArtifact> m_artifact;
    QUrl m_destination;
    bool m_frame = false;
};
} // namespace sceneforge::media
