#pragma once

#include <QObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>
#include <memory>

namespace sceneforge::project { class ProjectController; }
namespace sceneforge::documents {

class DocumentExportController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY changed)
    Q_PROPERTY(QString previewText READ previewText NOTIFY changed)
    Q_PROPERTY(QStringList fields READ fields NOTIFY changed)
    Q_PROPERTY(QStringList warnings READ warnings NOTIFY changed)
    Q_PROPERTY(QVariantList selections READ selections NOTIFY changed)
    Q_PROPERTY(bool acknowledged READ acknowledged WRITE setAcknowledged NOTIFY changed)
    Q_PROPERTY(bool canExport READ canExport NOTIFY changed)
    Q_PROPERTY(QUrl outputUrl READ outputUrl NOTIFY changed)
    Q_PROPERTY(QString outputPath READ outputPath NOTIFY changed)
public:
    explicit DocumentExportController(project::ProjectController* project, QObject* parent = nullptr,
                                      const QString& workerPath = {}, int timeoutMs = 60000);
    ~DocumentExportController() override;
    QString state() const { return m_state; }
    QString errorMessage() const { return m_error; }
    QString previewText() const { return m_snapshot.value("preview").toString(); }
    QStringList fields() const { return m_snapshot.value("fields").toStringList(); }
    QStringList warnings() const { return m_snapshot.value("warnings").toStringList(); }
    QVariantList selections() const { return m_snapshot.value("selections").toList(); }
    bool acknowledged() const { return m_acknowledged; }
    bool canExport() const;
    QUrl outputUrl() const { return m_output; }
    QString outputPath() const { return m_output.toLocalFile(); }
    void setAcknowledged(bool value);
    Q_INVOKABLE bool prepare(const QVariantMap& options);
    Q_INVOKABLE bool exportTo(const QUrl& destination);
    Q_INVOKABLE void cancel();
signals:
    void changed();
private:
    void finish(int exitCode, QProcess::ExitStatus status);
    void fail(const QString& message);
    project::ProjectController* m_project;
    QString m_workerPath;
    int m_timeoutMs;
    QProcess m_worker;
    QTimer m_timeout;
    std::unique_ptr<QTemporaryDir> m_temporary;
    QVariantMap m_options;
    QVariantMap m_snapshot;
    QString m_projectId;
    QString m_state = QStringLiteral("idle");
    QString m_error;
    QUrl m_destination;
    QUrl m_output;
    bool m_acknowledged = false;
};

} // 命名空间 sceneforge::documents
