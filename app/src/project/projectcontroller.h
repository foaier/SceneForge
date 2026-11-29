#pragma once

#include "projectinfo.h"
#include "projectdraft.h"
#include "projectrepository.h"

#include <QObject>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QTimer>

namespace sceneforge::project {

class ProjectController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString libraryRoot READ libraryRoot NOTIFY libraryChanged)
    Q_PROPERTY(QVariantList projects READ projects NOTIFY libraryChanged)
    Q_PROPERTY(QVariantMap projectRemovalPreview READ projectRemovalPreview NOTIFY projectRemovalPreviewChanged)
    Q_PROPERTY(QStringList libraryIssues READ libraryIssues NOTIFY libraryChanged)
    Q_PROPERTY(bool hasOpenProject READ hasOpenProject NOTIFY projectChanged)
    Q_PROPERTY(QString currentProjectId READ currentProjectId NOTIFY projectChanged)
    Q_PROPERTY(QString currentProjectName READ currentProjectName NOTIFY projectChanged)
    Q_PROPERTY(QString currentProjectPath READ currentProjectPath NOTIFY projectChanged)
    Q_PROPERTY(QString currentProjectType READ currentProjectType NOTIFY projectChanged)
    Q_PROPERTY(QString currentProjectContentStatus READ currentProjectContentStatus NOTIFY draftChanged)
    Q_PROPERTY(QVariantList episodes READ episodes NOTIFY draftChanged)
    Q_PROPERTY(QString currentEpisodeId READ currentEpisodeId NOTIFY episodeChanged)
    Q_PROPERTY(QString currentEpisodeTitle READ currentEpisodeTitle NOTIFY episodeChanged)
    Q_PROPERTY(QString currentEpisodeContentStatus READ currentEpisodeContentStatus NOTIFY draftChanged)
    Q_PROPERTY(QVariantMap currentEpisodeBrief READ currentEpisodeBrief NOTIFY draftChanged)
    Q_PROPERTY(QVariantMap currentProjectStory READ currentProjectStory NOTIFY draftChanged)
    Q_PROPERTY(QVariantList scenes READ scenes NOTIFY draftChanged)
    Q_PROPERTY(QVariantList allScenes READ allScenes NOTIFY draftChanged)
    Q_PROPERTY(QVariantList scriptBlocks READ scriptBlocks NOTIFY draftChanged)
    Q_PROPERTY(QVariantList shots READ shots NOTIFY draftChanged)
    Q_PROPERTY(QVariantList visualReferences READ visualReferences NOTIFY draftChanged)
    Q_PROPERTY(QVariantList scriptVersions READ scriptVersions NOTIFY draftChanged)
    Q_PROPERTY(QVariantMap qualityReport READ qualityReport NOTIFY qualityReportChanged)
    Q_PROPERTY(QVariantList storyImpacts READ storyImpacts NOTIFY storyImpactsChanged)
    Q_PROPERTY(QVariantList aiGenerationTasks READ aiGenerationTasks NOTIFY aiGenerationTasksChanged)
    Q_PROPERTY(bool scriptTextEditable READ scriptTextEditable NOTIFY draftChanged)
    Q_PROPERTY(QVariantList bibleItems READ bibleItems NOTIFY draftChanged)
    Q_PROPERTY(QVariantList projectHistory READ projectHistory NOTIFY historyChanged)
    Q_PROPERTY(QVariantList episodeHistory READ episodeHistory NOTIFY historyChanged)
    Q_PROPERTY(QString operationMessage READ operationMessage NOTIFY operationMessageChanged)
    Q_PROPERTY(QString lastSavedAt READ lastSavedAt NOTIFY projectChanged)
    Q_PROPERTY(QString briefDescription READ briefDescription NOTIFY draftChanged)
    Q_PROPERTY(QString briefGenre READ briefGenre NOTIFY draftChanged)
    Q_PROPERTY(QString briefTheme READ briefTheme NOTIFY draftChanged)
    Q_PROPERTY(QString briefTargetAudience READ briefTargetAudience NOTIFY draftChanged)
    Q_PROPERTY(QString briefTone READ briefTone NOTIFY draftChanged)
    Q_PROPERTY(QString briefTargetDuration READ briefTargetDuration NOTIFY draftChanged)
    Q_PROPERTY(QString briefLanguage READ briefLanguage NOTIFY draftChanged)
    Q_PROPERTY(QString briefPlatformDirection READ briefPlatformDirection NOTIFY draftChanged)
    Q_PROPERTY(QString briefRequiredElements READ briefRequiredElements NOTIFY draftChanged)
    Q_PROPERTY(QString briefForbiddenElements READ briefForbiddenElements NOTIFY draftChanged)
    Q_PROPERTY(QString scriptText READ scriptText NOTIFY draftChanged)
    Q_PROPERTY(QString saveStatus READ saveStatus NOTIFY saveStatusChanged)
    Q_PROPERTY(QString saveStatusLabel READ saveStatusLabel NOTIFY saveStatusChanged)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY errorMessageChanged)

public:
    explicit ProjectController(QObject* parent = nullptr);

    QString libraryRoot() const;
    QVariantList projects() const;
    QVariantMap projectRemovalPreview() const;
    QStringList libraryIssues() const;
    bool hasOpenProject() const;
    QString currentProjectId() const;
    QString currentProjectName() const;
    QString currentProjectPath() const;
    QString currentProjectType() const;
    QString currentProjectContentStatus() const;
    QVariantList episodes() const;
    QString currentEpisodeId() const;
    QString currentEpisodeTitle() const;
    QString currentEpisodeContentStatus() const;
    QVariantMap currentEpisodeBrief() const;
    QVariantMap currentProjectStory() const;
    QVariantList scenes() const;
    QVariantList allScenes() const;
    QVariantList scriptBlocks() const;
    QVariantList shots() const;
    QVariantList visualReferences() const;
    QVariantList scriptVersions() const;
    QVariantMap qualityReport() const;
    QVariantList storyImpacts() const;
    QVariantList aiGenerationTasks() const;
    bool scriptTextEditable() const;
    QVariantList bibleItems() const;
    QVariantList projectHistory() const;
    QVariantList episodeHistory() const;
    QString operationMessage() const;
    QString lastSavedAt() const;
    QString briefDescription() const;
    QString briefGenre() const;
    QString briefTheme() const;
    QString briefTargetAudience() const;
    QString briefTone() const;
    QString briefTargetDuration() const;
    QString briefLanguage() const;
    QString briefPlatformDirection() const;
    QString briefRequiredElements() const;
    QString briefForbiddenElements() const;
    QString scriptText() const;
    QString saveStatus() const;
    QString saveStatusLabel() const;
    QString errorMessage() const;

    Q_INVOKABLE bool setLibraryRoot(const QString& path);
    Q_INVOKABLE bool setLibraryRootUrl(const QUrl& url);
    Q_INVOKABLE void refreshProjects();
    Q_INVOKABLE bool createProject(const QString& name,
                                  const QString& initialDescription,
                                  const QString& projectType = QStringLiteral("single_short"),
                                  const QString& templateId = QString());
    Q_INVOKABLE bool openProject(const QString& projectPath);
    Q_INVOKABLE bool renameProject(const QString& name);
    Q_INVOKABLE bool closeProject();
    Q_INVOKABLE bool createProjectPackage(const QString& parentDirectory,
                                          bool includeMedia = true);
    Q_INVOKABLE bool createProjectPackageWithOptions(const QString& parentDirectory,
                                                     const QVariantMap& options);
    Q_INVOKABLE bool restoreProjectPackage(const QString& packagePath);
    Q_INVOKABLE bool duplicateProject(const QString& projectPath);
    Q_INVOKABLE bool setProjectArchived(const QString& projectPath, bool archived);
    Q_INVOKABLE bool previewProjectRemoval(const QString& projectPath);
    Q_INVOKABLE void cancelProjectRemoval();
    Q_INVOKABLE bool backupProjectBeforeRemoval(const QString& parentDirectory);
    Q_INVOKABLE bool confirmProjectRemoval();
    Q_INVOKABLE bool selectEpisode(const QString& episodeId);
    Q_INVOKABLE bool createEpisode(const QString& title);
    Q_INVOKABLE bool renameEpisode(const QString& episodeId, const QString& title);
    Q_INVOKABLE bool duplicateEpisode(const QString& episodeId);
    Q_INVOKABLE bool removeEpisode(const QString& episodeId);
    Q_INVOKABLE bool moveEpisode(const QString& episodeId, int direction);
    Q_INVOKABLE bool createScene();
    Q_INVOKABLE bool removeScene(const QString& sceneId);
    Q_INVOKABLE bool duplicateScene(const QString& sceneId);
    Q_INVOKABLE bool updateSceneTitle(const QString& sceneId, const QString& title);
    Q_INVOKABLE bool updateSceneQualityFields(const QString& sceneId,
                                              const QString& goal,
                                              const QString& conflictOrTurn,
                                              const QString& targetDurationSeconds);
    Q_INVOKABLE bool moveScene(const QString& sceneId, int direction);
    Q_INVOKABLE bool setSceneContentStatus(const QString& sceneId, const QString& status);
    Q_INVOKABLE QVariantList sceneHistory(const QString& sceneId);
    Q_INVOKABLE bool createShot(const QString& sceneId);
    Q_INVOKABLE bool updateShot(const QString& shotId,
                                const QString& title,
                                const QString& description);
    Q_INVOKABLE bool setShotScriptBlock(const QString& shotId,
                                        const QString& blockId,
                                        bool linked);
    Q_INVOKABLE bool setShotBibleReference(const QString& shotId,
                                           const QString& itemId,
                                           bool linked);
    Q_INVOKABLE bool setShotContentStatus(const QString& shotId, const QString& status);
    Q_INVOKABLE bool removeShot(const QString& shotId);
    Q_INVOKABLE bool createVisualReference(const QString& sceneId);
    Q_INVOKABLE bool updateVisualReference(const QString& referenceId,
                                           const QString& title,
                                           const QString& description,
                                           const QString& usage);
    Q_INVOKABLE bool setVisualReferenceShot(const QString& referenceId,
                                            const QString& shotId,
                                            bool linked);
    Q_INVOKABLE bool setVisualReferenceBibleItem(const QString& referenceId,
                                                 const QString& itemId,
                                                 bool linked);
    Q_INVOKABLE bool removeVisualReference(const QString& referenceId);
    Q_INVOKABLE bool createScriptBlock(const QString& blockType,
                                       const QString& sceneId = QString());
    Q_INVOKABLE bool updateScriptBlock(const QString& blockId,
                                       const QString& blockType,
                                       const QString& text);
    Q_INVOKABLE bool setScriptBlockScene(const QString& blockId, const QString& sceneId);
    Q_INVOKABLE bool setScriptBlockStatus(const QString& blockId, const QString& status);
    Q_INVOKABLE bool removeScriptBlock(const QString& blockId);
    Q_INVOKABLE bool moveScriptBlock(const QString& blockId, int direction);
    Q_INVOKABLE bool duplicateScriptBlock(const QString& blockId);
    Q_INVOKABLE bool splitScriptBlock(const QString& blockId, int cursorPosition);
    Q_INVOKABLE bool mergeScriptBlocks(const QString& firstBlockId,
                                       const QString& secondBlockId);
    Q_INVOKABLE QVariantList scriptBlockHistory(const QString& blockId);
    Q_INVOKABLE bool createScriptVersion(const QString& language,
                                         const QString& versionType,
                                         const QString& sourceVersionId = QString());
    Q_INVOKABLE bool updateScriptVersionBlock(const QString& versionId,
                                              const QString& blockId,
                                              const QString& text);
    Q_INVOKABLE bool setScriptVersionStatus(const QString& versionId, const QString& status);
    Q_INVOKABLE QString compareScriptVersions(const QString& firstVersionId,
                                              const QString& secondVersionId);
    Q_INVOKABLE bool restoreScriptVersion(const QString& versionId);
    Q_INVOKABLE QVariantList scriptVersionHistory(const QString& versionId);
    Q_INVOKABLE void runQualityCheck();
    Q_INVOKABLE bool setQualityFindingStatus(const QString& findingId,
                                             const QString& status);
    Q_INVOKABLE bool setStoryImpactIntentional(const QString& impactId,
                                               bool intentional,
                                               const QString& reason = QString());
    Q_INVOKABLE bool setStoryImpactReviewed(const QString& impactId, bool reviewed);
    Q_INVOKABLE QVariantMap aiContextSnapshot(const QString& targetType,
                                              const QString& targetId,
                                              bool includeBrief,
                                              bool includeBible,
                                              bool includeScript) const;
    Q_INVOKABLE QString prepareAiTask(const QVariantMap& values);
    Q_INVOKABLE QVariantMap aiTask(const QString& taskId) const;
    Q_INVOKABLE bool updateAiTaskRequest(const QString& taskId,
                                         const QString& systemInstruction,
                                         const QString& requestText);
    Q_INVOKABLE bool setAiTaskRunning(const QString& taskId);
    Q_INVOKABLE bool completeAiTask(const QString& taskId,
                                    const QString& candidateText,
                                    const QVariantMap& usage);
    Q_INVOKABLE bool failAiTask(const QString& taskId,
                               const QString& category,
                               const QString& message);
    Q_INVOKABLE bool cancelAiTask(const QString& taskId);
    Q_INVOKABLE bool updateAiTaskCandidate(const QString& taskId,
                                           const QString& candidateText);
    Q_INVOKABLE bool saveAiTaskCandidateAsScriptVersion(const QString& taskId,
                                                        int candidateIndex = -1);
    Q_INVOKABLE bool saveAiTaskCandidatesAsScriptVersions(const QString& taskId);
    Q_INVOKABLE bool acceptAiTask(const QString& taskId);
    Q_INVOKABLE bool acceptAiBibleCandidates(const QString& taskId,
                                            const QString& candidatesJson);
    Q_INVOKABLE bool acceptAiBibleUpdateCandidates(const QString& taskId,
                                                   const QString& candidatesJson);
    Q_INVOKABLE bool rejectAiTask(const QString& taskId);
    Q_INVOKABLE bool createBibleItem(const QString& itemType,
                                     const QString& name,
                                     const QString& description);
    Q_INVOKABLE bool updateBibleItem(const QString& itemId,
                                     const QString& name,
                                     const QString& description);
    Q_INVOKABLE bool updateBibleItemDetail(const QString& itemId,
                                           const QString& field,
                                           const QString& value);
    Q_INVOKABLE bool setBibleItemCertaintyStatus(const QString& itemId,
                                                 const QString& status);
    Q_INVOKABLE bool addBibleItemReference(const QString& itemId,
                                           const QString& source,
                                           const QString& purpose);
    Q_INVOKABLE bool removeBibleItemReference(const QString& itemId, int index);
    Q_INVOKABLE QVariantList bibleItemHistory(const QString& itemId);
    Q_INVOKABLE bool removeBibleItem(const QString& itemId);
    Q_INVOKABLE bool setEpisodeBibleReference(const QString& itemId, bool referenced);
    Q_INVOKABLE bool acceptEpisodeSuggestions();
    Q_INVOKABLE bool setProjectContentConfirmed(bool confirmed);
    Q_INVOKABLE bool setEpisodeContentConfirmed(bool confirmed);
    Q_INVOKABLE bool updateEpisodeField(const QString& field, const QString& value);
    Q_INVOKABLE bool updateDraftField(const QString& field, const QString& value);
    Q_INVOKABLE void retrySave();
    Q_INVOKABLE void clearError();

public slots:
    void markUnsaved();
    void markSaving();
    void markSaved();
    void markSaveFailed(const QString& message);

signals:
    void libraryChanged();
    void projectRemovalPreviewChanged();
    void projectChanged();
    void episodeChanged();
    void saveStatusChanged();
    void draftChanged();
    void historyChanged();
    void qualityReportChanged();
    void storyImpactsChanged();
    void aiGenerationTasksChanged();
    void operationMessageChanged();
    void errorMessageChanged();

private:
    enum class SaveState {
        Closed,
        Saved,
        Saving,
        Unsaved,
        Failed
    };

    void setError(const QString& message);
    void setOperationMessage(const QString& message);
    void setSaveState(SaveState state);
    void saveDraftNow();
    EpisodeDraft* selectedEpisode();
    const EpisodeDraft* selectedEpisode() const;
    void markDraftChanged();
    void refreshHistory();
    void refreshStoryImpacts();
    void invalidateConfirmation(EpisodeDraft* episode = nullptr);
    void invalidateBibleReferences(const QString& itemId);
    bool persistDraftImmediately(QString* errorMessage = nullptr);
    bool saveAiTaskCandidateVersions(const QString& taskId,
                                    int candidateIndex,
                                    bool allCandidates);
    AiGenerationTaskDraft* findAiTask(const QString& taskId);
    const AiGenerationTaskDraft* findAiTask(const QString& taskId) const;

    ProjectRepository m_repository;
    QVariantList m_projects;
    QVariantMap m_projectRemovalPreview;
    QStringList m_libraryIssues;
    QString m_errorMessage;
    QString m_operationMessage;
    ProjectDraft m_draft;
    QString m_selectedEpisodeId;
    QVariantList m_projectHistory;
    QVariantList m_episodeHistory;
    QVariantMap m_qualityReport;
    QVariantList m_storyImpacts;
    SaveState m_saveState = SaveState::Closed;
    QTimer m_autosaveTimer;
};

} // 命名空间 sceneforge::project
