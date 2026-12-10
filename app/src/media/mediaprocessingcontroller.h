#pragma once

#include <QObject>
#include <QVariantList>
#include <QVariantMap>
#include <QThread>
#include <QSet>
#include <QUrl>
#include <atomic>
#include <memory>

namespace sceneforge::media {

// Independent media-tool workflow.  It deliberately works on source files rather
// than editing the project timeline: every item is staged, verified, and then
// published next to a provenance record.  The operation is usable from QML and
// from the focused media-processing tests.
class MediaProcessingController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool prepared READ prepared NOTIFY changed)
    Q_PROPERTY(bool acknowledged READ acknowledged WRITE setAcknowledged NOTIFY changed)
    Q_PROPERTY(int progress READ progress NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QVariantList rows READ rows NOTIFY changed)
    Q_PROPERTY(QVariantMap report READ report NOTIFY changed)
public:
    explicit MediaProcessingController(QObject* parent = nullptr, QString ffmpegPath = {});
    ~MediaProcessingController() override;

    bool busy() const { return m_thread != nullptr; }
    bool prepared() const { return m_prepared; }
    bool acknowledged() const { return m_acknowledged; }
    int progress() const { return m_progress; }
    QString status() const { return m_status; }
    QString message() const { return m_message; }
    QVariantList rows() const { return m_rows; }
    QVariantMap report() const { return m_report; }

    Q_INVOKABLE QVariantMap prepare(const QVariantList& sources, const QVariantMap& options);
    Q_INVOKABLE void setAcknowledged(bool value);
    Q_INVOKABLE bool start();
    Q_INVOKABLE bool retryIncomplete();
    Q_INVOKABLE void cancelItem(int index);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void reset();
    Q_INVOKABLE QString localPath(const QVariant& value) const;

signals:
    void changed();
    void progressRequested(int value, const QString& message);

private:
    struct Prepared;
    struct Outcome;
    bool validateSource(const QString& path, qint64* size, QString* error) const;
    void finish();
    QString m_ffmpeg;
    std::shared_ptr<Prepared> m_plan;
    std::shared_ptr<Outcome> m_outcome;
    QThread* m_thread = nullptr;
    std::shared_ptr<std::atomic_bool> m_cancelled;
    QList<std::shared_ptr<std::atomic_bool>> m_itemCancellations;
    QVariantList m_rows;
    QVariantList m_previousRows;
    QSet<int> m_completedItemIndexes;
    QVariantMap m_report;
    QString m_status = QStringLiteral("idle");
    QString m_message;
    int m_progress = 0;
    bool m_prepared = false;
    bool m_acknowledged = false;
    bool m_retrying = false;
};

} // namespace sceneforge::media
