#pragma once

#include "projectinfo.h"
#include "projectdraft.h"
#include "editsequencehistory.h"
#include "../platform/trash.h"

#include <QList>
#include <QJsonObject>
#include <QLockFile>
#include <QSqlDatabase>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include <memory>

namespace sceneforge::project {

class ProjectRepository final {
public:
    ProjectRepository() = default;
    ~ProjectRepository();

    ProjectRepository(const ProjectRepository&) = delete;
    ProjectRepository& operator=(const ProjectRepository&) = delete;

    bool setLibraryRoot(const QString& path, QString* errorMessage);
    QString libraryRoot() const;

    QList<ProjectInfo> listProjects(QStringList* issues) const;
    bool createProject(const QString& name,
                       const QString& initialDescription,
                       const QString& projectType,
                       ProjectInfo* project,
                       QString* errorMessage,
                       const QString& requestedId = {});
    bool openProject(const QString& projectPath,
                     ProjectInfo* project,
                     QString* errorMessage);
    bool renameProject(const QString& name, QString* errorMessage);
    bool loadDraft(ProjectDraft* draft, QString* errorMessage) const;
    QVariantMap trustCatalog(const ProjectDraft& draft, QString* error) const;
    bool setArchived(bool archived, QString* errorMessage);
    bool moveToTrash(QString* errorMessage, const platform::TrashOperation& operation = {});
    bool saveDraft(const ProjectDraft& draft,
                   QString* errorMessage, const QHash<QString, QString>& mergedEpisodes = {},
                   const QHash<QString, QString>& mergedTargets = {}, const SequenceHistoryMove* historyMove = nullptr);
    bool editSequenceHistory(const EditSequenceDraft& sequence, SequenceEditHistory* history, QString* error) const;
    QVariantList loadHistory(const QString& scopeType,
                             const QString& scopeId,
                             QString* errorMessage) const;
    bool createStoryboardVersion(const QString& episodeId,
                                 const QString& title,
                                 const QJsonObject& snapshot,
                                 QString* errorMessage);
    QVariantMap loadQualityFindingReviews(QString* errorMessage) const;
    QVariantMap trustRecords(const QString& scope, QString* error) const;
    QVariantList trustRecordHistory(const QString& key, int offset, QString* error) const;
    bool appendTrustRecord(const QString& scope, const QString& key, const QVariantMap& data,
        const QString& expectedRecordId, QString* error);
    bool appendDeliveryReview(const QVariantMap& report, QString* errorMessage);
    QVariantList deliveryReviewHistory(QString* errorMessage) const;
    QVariantMap deliveryPreferences(QString* errorMessage) const;
    bool saveDeliveryPreferences(const QVariantMap& preferences, QString* errorMessage);
    bool replaceSequenceReviewRun(const QString& versionId, const QString& revisionId, qint64 firstFrame, qint64 endFrame,
        const QVariantList& findings, const QVariantMap& analysis, QString* errorMessage);
    QVariantMap loadSequenceReviewWorkspace(const QString& versionId, const QString& revisionId, QString* errorMessage) const;
    bool setQualityFindingStatus(const QString& findingId,
                                 const QString& status,
                                 QString* errorMessage, const QString& reason = {});
    QVariantList loadStoryImpacts(QString* errorMessage) const;
    bool setStoryImpactReview(const QString& impactId,
                              const QString& status,
                              const QString& reason,
                              QString* errorMessage);
    void closeProject();

    bool hasOpenProject() const;
    ProjectInfo currentProject() const;

private:
    bool openConnection(const QString& databasePath,
                        const QString& connectionName,
                        QSqlDatabase* database,
                        QString* errorMessage) const;
    bool initializeProjectDatabase(QSqlDatabase& database,
                                   const ProjectInfo& project,
                                   const ProjectDraft& draft,
                                   QString* errorMessage) const;
    bool migrateProjectDatabase(QSqlDatabase& database,
                                const QString& projectPath,
                                QString* errorMessage) const;
    bool readProjectInfo(QSqlDatabase& database,
                         const QString& projectPath,
                         ProjectInfo* project,
                         QString* errorMessage) const;
    bool isDirectChildOfLibrary(const QString& projectPath) const;
    void releaseDatabase();

    QString m_libraryRoot;
    QString m_connectionName;
    QSqlDatabase m_database;
    std::unique_ptr<QLockFile> m_projectLock;
    ProjectInfo m_currentProject;
};

} // 命名空间 sceneforge::project
