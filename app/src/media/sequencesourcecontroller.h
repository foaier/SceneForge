#pragma once
#include "decodedmediaprobe.h"
#include "../project/sequencesourcechoices.h"
#include <QObject>
#include <QThread>
#include <memory>

namespace sceneforge::project { class ProjectController; }
namespace sceneforge::media {
class SequenceSourceController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QVariantMap supportReport READ supportReport NOTIFY changed)
    Q_PROPERTY(QString reviewToken READ reviewToken NOTIFY changed)
public:
    explicit SequenceSourceController(project::ProjectController* projects, QObject* parent = nullptr, QString workerPath = {});
    ~SequenceSourceController() override;
    bool busy() const { return m_thread != nullptr; }
    QString status() const { return m_status; }
    QString message() const { return m_message; }
    QVariantMap supportReport() const { return m_supportReport; }
    QString reviewToken() const { return m_reviewToken; }
    Q_INVOKABLE QVariantList choices(const QVariantMap& baseline, const QString& type) const;
    Q_INVOKABLE bool add(const QVariantMap& baseline, const QString& trackId, const QString& choiceKey, int streamIndex, double start);
    Q_INVOKABLE bool confirmLimited(const QString& token, bool accepted);
    Q_INVOKABLE void clearReview();
    Q_INVOKABLE void cancel();
signals:
    void changed();
private:
    void finish();
    void invalidate();
    bool startAdd(const QVariantMap& baseline, const QString& trackId, const QString& choiceKey, int streamIndex, double start, const QString& acceptedRevision);
    project::ProjectController* m_projects;
    QString m_worker, m_status = "idle", m_message, m_trackId;
    QVariantMap m_baseline;
    QVariantMap m_supportReport;
    QString m_reviewToken, m_acceptedRevision;
    int m_streamIndex = -1;
    project::SequenceSourceChoice m_choice;
    qint64 m_start = 0;
    bool m_invalidated = false;
    QThread* m_thread = nullptr;
    std::shared_ptr<std::atomic_bool> m_cancelled;
    struct Result { bool success = false; DecodedStreamProbe probe; QVariantMap report; QString error; };
    std::shared_ptr<Result> m_result;
};
} // 命名空间 sceneforge::media
