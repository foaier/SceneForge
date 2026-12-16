#pragma once

#include "sequenceexportrequest.h"
#include "sequencecompatibility.h"
#include <QObject>
#include <QThread>
#include <QUrl>
#include <atomic>
#include <memory>

namespace sceneforge::project { class ProjectController; }

namespace sceneforge::media {

struct SequenceExportWorkers {
    QString probe, worker;
    QString mix;
};

class SequenceExportController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool canExport READ canExport NOTIFY changed)
    Q_PROPERTY(bool canExportAudio READ canExportAudio NOTIFY changed)
    Q_PROPERTY(bool acknowledged READ acknowledged NOTIFY changed)
    Q_PROPERTY(int progress READ progress NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QVariantMap report READ report NOTIFY changed)
    Q_PROPERTY(QUrl outputUrl READ outputUrl NOTIFY changed)
public:
    explicit SequenceExportController(project::ProjectController* projects, QObject* parent = nullptr,
        SequenceExportWorkers workers = {});
    ~SequenceExportController() override;
    bool busy() const { return m_thread != nullptr; }
    bool canExport() const;
    bool canExportAudio() const;
    bool acknowledged() const { return m_acknowledged; }
    int progress() const { return m_progress; }
    QString status() const { return m_status; }
    QString message() const { return m_message; }
    QVariantMap report() const { return m_report; }
    QUrl outputUrl() const { return m_output; }
    Q_INVOKABLE QVariantMap plan(const QVariantMap& baseline, const QVariantMap& options) const;
    Q_INVOKABLE bool prepare(const QVariantMap& baseline, const QVariantMap& options);
    Q_INVOKABLE QVariantList deliveryPresets() const;
    Q_INVOKABLE QVariantMap deliveryHistory(const QVariantMap& baseline, const QVariantMap& options) const;
    Q_INVOKABLE bool reviewDeliveryFinding(const QString& findingId, const QString& status, const QString& reason);
    Q_INVOKABLE bool confirmLimited(const QString& digest, bool accepted);
    Q_INVOKABLE void setAcknowledged(bool value);
    Q_INVOKABLE bool exportTo(const QUrl& destination);
    Q_INVOKABLE bool exportAudioTo(const QUrl& destination);
    Q_INVOKABLE bool exportSubtitlesTo(const QUrl& destination, const QString& format);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void reset();
signals:
    void changed();
    void progressRequested(int value, const QString& message);
private:
    struct Prepared;
    struct Outcome;
    void contextChanged();
    void finish();
    bool parseOptions(const QVariantMap& values, SequenceExportOptions* output, QString* error) const;
    QVariantMap deliveryTarget(const QVariantMap& baseline, const QVariantMap& options) const;
    project::ProjectController* m_projects;
    SequenceExportWorkers m_workers;
    QVariantMap m_baseline, m_report;
    std::shared_ptr<Prepared> m_prepared;
    std::shared_ptr<Outcome> m_outcome;
    QThread* m_thread = nullptr;
    std::shared_ptr<std::atomic_bool> m_cancelled;
    QUrl m_output;
    QString m_status = "idle", m_message;
    int m_progress = 0;
    bool m_acknowledged = false, m_invalidated = false, m_timedOut = false;
};

} // namespace sceneforge::media
