#pragma once

#include "documentimport.h"
#include "importreviewmodel.h"

#include <QObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <QLockFile>
#include <memory>

namespace sceneforge::project { class ProjectController; }

namespace sceneforge::documents {

class DocumentImportController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY changed)
    Q_PROPERTY(QString sourceName READ sourceName NOTIFY changed)
    Q_PROPERTY(QVariantMap target READ target NOTIFY changed)
    Q_PROPERTY(QStringList warnings READ warnings NOTIFY changed)
    Q_PROPERTY(ImportReviewModel* reviewModel READ reviewModel CONSTANT)
    Q_PROPERTY(bool canConfirm READ canConfirm NOTIFY changed)
    Q_PROPERTY(bool acknowledged READ acknowledged WRITE setAcknowledged NOTIFY changed)
    Q_PROPERTY(bool newProject READ newProject NOTIFY changed)
    Q_PROPERTY(QVariantList episodePlan READ episodePlan NOTIFY changed)
    Q_PROPERTY(QVariantList availableEpisodes READ availableEpisodes NOTIFY changed)
    Q_PROPERTY(QVariantList savedDrafts READ savedDrafts NOTIFY draftsChanged)
    Q_PROPERTY(QString draftStatus READ draftStatus NOTIFY changed)
public:
    explicit DocumentImportController(project::ProjectController* project, QObject* parent = nullptr,
                                      const QString& workerPath = {}, int timeoutMs = 30000);
    ~DocumentImportController() override;
    QString state() const { return m_state; }
    QString errorMessage() const { return m_error; }
    QString sourceName() const { return m_input.sourceName; }
    QVariantMap target() const { return m_target; }
    QStringList warnings() const { return m_warnings; }
    ImportReviewModel* reviewModel() { return &m_review; }
    bool canConfirm() const;
    bool acknowledged() const { return m_acknowledged; }
    bool newProject() const { return m_input.newProject; }
    QVariantList episodePlan() const { return m_input.episodePlan; }
    QVariantList availableEpisodes() const;
    QVariantList savedDrafts() const;
    QString draftStatus() const { return m_draftStatus; }
    void setAcknowledged(bool acknowledged);
    Q_INVOKABLE bool begin(const QUrl& source);
    Q_INVOKABLE bool cancel();
    Q_INVOKABLE bool suspend();
    Q_INVOKABLE bool flushDraft();
    Q_INVOKABLE bool resume(const QString& id);
    Q_INVOKABLE bool discardSavedDraft(const QString& id);
    Q_INVOKABLE bool configureNewProject(const QString& title, const QString& type);
    Q_INVOKABLE bool suggestEpisodes();
    Q_INVOKABLE bool addPlannedEpisode(const QString& title);
    Q_INVOKABLE bool includeExistingEpisode(const QString& id);
    Q_INVOKABLE bool refreshPlannedTargets();
    Q_INVOKABLE bool renamePlannedEpisode(const QString& id, const QString& title);
    Q_INVOKABLE bool removePlannedEpisode(const QString& id);
    Q_INVOKABLE bool assignEpisode(int index, const QString& id, bool following = false);
    Q_INVOKABLE bool chooseTarget(const QString& episodeId);
    Q_INVOKABLE bool confirm();
    Q_INVOKABLE QUrl previewSourceUrl() const;
signals:
    void changed();
    void draftsChanged();
private:
    void finish(int exitCode, QProcess::ExitStatus status);
    void fail(const QString& message);
    bool saveDraft();
    bool lockDraft();
    void scheduleSave();
    void updateTarget();
    void updateWarnings();
    project::ProjectController* m_project;
    QString m_workerPath;
    int m_timeoutMs;
    QProcess m_worker;
    QTimer m_timeout;
    QTimer m_draftSaveTimer;
    ImportReviewModel m_review;
    std::unique_ptr<QTemporaryDir> m_temporary;
    ScriptImport m_input;
    QVariantMap m_target;
    QStringList m_warnings;
    QString m_state = QStringLiteral("idle");
    QString m_error;
    bool m_acknowledged = false;
    QString m_library;
    QString m_draftStatus;
    QString m_draftError;
    std::unique_ptr<QLockFile> m_draftLock;
};

} // 命名空间 sceneforge::documents
