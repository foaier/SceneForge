#pragma once

#include "projectinfo.h"
#include "projectdraft.h"
#include "projectrepository.h"
#include "../ai/aivideogenerationcontract.h"

#include <QObject>
#include <QHash>
#include <QByteArray>
#include <QJsonObject>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QTimer>

namespace sceneforge::project {

class ProjectPackageJob;

class ProjectController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString libraryRoot READ libraryRoot NOTIFY libraryChanged)
    Q_PROPERTY(QVariantList projects READ projects NOTIFY libraryChanged)
    Q_PROPERTY(bool projectDuplicateBusy READ projectDuplicateBusy NOTIFY projectDuplicateChanged)
    Q_PROPERTY(QVariantMap projectDuplicateStatus READ projectDuplicateStatus NOTIFY projectDuplicateChanged)
    Q_PROPERTY(QVariantMap projectRemovalPreview READ projectRemovalPreview NOTIFY projectRemovalPreviewChanged)
    Q_PROPERTY(bool projectRemovalBusy READ projectRemovalBusy NOTIFY projectRemovalChanged)
    Q_PROPERTY(QVariantMap projectRemovalStatus READ projectRemovalStatus NOTIFY projectRemovalChanged)
    Q_PROPERTY(bool removalPreviewBusy READ removalPreviewBusy NOTIFY removalPreviewChanged)
    Q_PROPERTY(QVariantMap removalPreviewStatus READ removalPreviewStatus NOTIFY removalPreviewChanged)
    Q_PROPERTY(bool removalBackupBusy READ removalBackupBusy NOTIFY removalBackupChanged)
    Q_PROPERTY(QVariantMap removalBackupStatus READ removalBackupStatus NOTIFY removalBackupChanged)
    Q_PROPERTY(QVariantMap projectPackagePreview READ projectPackagePreview NOTIFY projectPackagePreviewChanged)
    Q_PROPERTY(bool packagePreviewBusy READ packagePreviewBusy NOTIFY packagePreviewChanged)
    Q_PROPERTY(QVariantMap packagePreviewStatus READ packagePreviewStatus NOTIFY packagePreviewChanged)
    Q_PROPERTY(QVariantMap packageRestorePreview READ packageRestorePreview NOTIFY packageRestorePreviewChanged)
    Q_PROPERTY(bool packageRestorePreviewBusy READ packageRestorePreviewBusy NOTIFY packageRestorePreviewTaskChanged)
    Q_PROPERTY(QVariantMap packageRestorePreviewStatus READ packageRestorePreviewStatus NOTIFY packageRestorePreviewTaskChanged)
    Q_PROPERTY(bool packageCreateBusy READ packageCreateBusy NOTIFY packageCreateChanged)
    Q_PROPERTY(QVariantMap packageCreateStatus READ packageCreateStatus NOTIFY packageCreateChanged)
    Q_PROPERTY(bool packageRestoreBusy READ packageRestoreBusy NOTIFY packageRestoreChanged)
    Q_PROPERTY(QVariantMap packageRestoreStatus READ packageRestoreStatus NOTIFY packageRestoreChanged)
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
    Q_PROPERTY(QVariantList mediaAssets READ mediaAssets NOTIFY draftChanged)
    Q_PROPERTY(QVariantList trustAssets READ trustAssets NOTIFY draftChanged)
    Q_PROPERTY(QObject* credentialInspector READ credentialInspector CONSTANT)
    Q_PROPERTY(QVariantList editSequences READ editSequences NOTIFY draftChanged)
    Q_PROPERTY(QVariantList shotWorkflowStatuses READ shotWorkflowStatuses CONSTANT)
    Q_PROPERTY(QVariantList visualReferences READ visualReferences NOTIFY draftChanged)
    Q_PROPERTY(QVariantList scriptVersions READ scriptVersions NOTIFY draftChanged)
    Q_PROPERTY(QVariantMap qualityReport READ qualityReport NOTIFY qualityReportChanged)
    Q_PROPERTY(QVariantList storyImpacts READ storyImpacts NOTIFY storyImpactsChanged)
    Q_PROPERTY(QVariantList aiGenerationTasks READ aiGenerationTasks NOTIFY aiGenerationTasksChanged)
    Q_PROPERTY(bool aiGenerationBusy READ aiGenerationBusy NOTIFY aiGenerationActivityChanged)
    Q_PROPERTY(QVariantList externalSendRecords READ externalSendRecords NOTIFY aiGenerationTasksChanged)
    Q_PROPERTY(QVariantList documentImports READ documentImports NOTIFY draftChanged)
    Q_PROPERTY(bool scriptTextEditable READ scriptTextEditable NOTIFY draftChanged)
    Q_PROPERTY(QVariantList bibleItems READ bibleItems NOTIFY draftChanged)
    Q_PROPERTY(QVariantList voiceProfiles READ voiceProfiles NOTIFY draftChanged)
    Q_PROPERTY(QVariantList voiceAuthorizations READ voiceAuthorizations NOTIFY draftChanged)
    Q_PROPERTY(QVariantList subtitleTracks READ subtitleTracks NOTIFY draftChanged)
    Q_PROPERTY(QVariantList soundCues READ soundCues NOTIFY draftChanged)
    Q_PROPERTY(QVariantList dialogueLines READ dialogueLines NOTIFY draftChanged)
    Q_PROPERTY(QVariantList dialogueSourceChoices READ dialogueSourceChoices NOTIFY draftChanged)
    Q_PROPERTY(bool audioIoBusy READ audioIoBusy NOTIFY audioIoChanged)
    Q_PROPERTY(QVariantList projectHistory READ projectHistory NOTIFY historyChanged)
    Q_PROPERTY(QVariantList episodeHistory READ episodeHistory NOTIFY historyChanged)
    Q_PROPERTY(QVariantList storyboardVersions READ storyboardVersions NOTIFY historyChanged)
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
    explicit ProjectController(QObject* parent = nullptr, platform::TrashOperation trashOperation = {});

    QString libraryRoot() const;
    QVariantList projects() const;
    QVariantMap projectRemovalPreview() const;
    bool projectRemovalBusy() const;
    bool projectDuplicateBusy() const;
    QVariantMap projectDuplicateStatus() const;
    QVariantMap projectRemovalStatus() const;
    bool removalPreviewBusy() const;
    QVariantMap removalPreviewStatus() const;
    bool removalBackupBusy() const;
    QVariantMap removalBackupStatus() const;
    QVariantMap projectPackagePreview() const;
    bool packagePreviewBusy() const;
    QVariantMap packagePreviewStatus() const;
    QVariantMap packageRestorePreview() const;
    bool packageRestorePreviewBusy() const;
    QVariantMap packageRestorePreviewStatus() const;
    bool packageRestoreBusy() const;
    bool packageCreateBusy() const;
    QVariantMap packageCreateStatus() const;
    QVariantMap packageRestoreStatus() const;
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
    QVariantList mediaAssets() const;
    QVariantList editSequences() const;
    Q_INVOKABLE QVariantMap editSequenceSnapshot(const QString& versionId = {}) const;
    Q_INVOKABLE QVariantMap convertSequencePosition(const QString& text, int numerator, int denominator,
        const QString& fromMode, const QString& toMode) const;
    Q_INVOKABLE QString createEditSequence(const QVariantMap& baseline, const QString& name, const QString& language,
        int rateNumerator, int rateDenominator, int width, int height);
    Q_INVOKABLE QString copyEditSequence(const QVariantMap& baseline, const QString& name);
    Q_INVOKABLE QString copyEditSequenceWithFormat(const QVariantMap& baseline, const QString& name,
                                                  const QVariantMap& values, bool confirmed);
    Q_INVOKABLE bool renameEditSequence(const QVariantMap& baseline, const QString& name);
    Q_INVOKABLE QVariantMap previewEditSequenceFormat(const QVariantMap& baseline, const QVariantMap& values) const;
    Q_INVOKABLE bool changeEditSequenceFormat(const QVariantMap& baseline, const QVariantMap& values, bool confirmed);
    Q_INVOKABLE QVariantMap editSequenceTiming(const QVariantMap& baseline) const;
    Q_INVOKABLE QVariantMap editSequenceGraphics(const QVariantMap& baseline) const;
    Q_INVOKABLE QVariantMap editSequenceLocks(const QVariantMap& baseline) const;
    Q_INVOKABLE bool setEditSequenceLocked(const QVariantMap& baseline, const QString& contentId, bool locked);
    Q_INVOKABLE QVariantMap editSequenceMoveItems(const QVariantMap& baseline) const;
    Q_INVOKABLE QVariantMap editSequenceSynchronization(const QVariantMap& baseline) const;
    Q_INVOKABLE QVariantMap previewEditSequenceSynchronization(const QVariantMap& baseline, const QVariantMap& values) const;
    Q_INVOKABLE bool applyEditSequenceSynchronization(const QVariantMap& baseline, const QVariantMap& values, const QString& confirmation);
    Q_INVOKABLE QVariantMap editSequenceMulticam(const QVariantMap& baseline) const;
    Q_INVOKABLE QVariantMap previewEditSequenceMulticam(const QVariantMap& baseline, const QVariantMap& values) const;
    Q_INVOKABLE bool applyEditSequenceMulticam(const QVariantMap& baseline, const QVariantMap& values, const QString& confirmation);
    Q_INVOKABLE QVariantMap editSequenceProduction(const QVariantMap& baseline) const;
    Q_INVOKABLE QVariantMap previewEditSequenceProduction(const QVariantMap& baseline, const QString& recordId, const QVariantMap& values) const;
    Q_INVOKABLE bool applyEditSequenceProduction(const QVariantMap& baseline, const QString& recordId, const QVariantMap& values, const QString& confirmation);
    Q_INVOKABLE QVariantMap previewEditSequenceMove(const QVariantMap& baseline, const QStringList& ids, const QString& offset) const;
    Q_INVOKABLE bool applyEditSequenceMove(const QVariantMap& baseline, const QStringList& ids, const QString& offset, const QString& confirmation);
    Q_INVOKABLE QVariantMap editSequenceAssemblyItems(const QVariantMap& baseline) const;
    Q_INVOKABLE QVariantMap previewEditSequenceAssembly(const QVariantMap& baseline, const QVariantMap& values) const;
    Q_INVOKABLE bool applyEditSequenceAssembly(const QVariantMap& baseline, const QVariantMap& values, const QString& confirmation);
    Q_INVOKABLE QVariantMap editSequenceVideoEffects(const QVariantMap& baseline) const;
    Q_INVOKABLE QVariantMap editSequenceAudioAutomation(const QVariantMap& baseline) const;
    Q_INVOKABLE QVariantMap previewSequenceAudioAutomation(const QVariantMap& baseline, const QVariantMap& values) const;
    Q_INVOKABLE bool applySequenceAudioAutomation(const QVariantMap& baseline, const QVariantMap& values, const QString& confirmation);
    Q_INVOKABLE QVariantMap editSequenceVideoRetime(const QVariantMap& baseline) const;
    Q_INVOKABLE QVariantMap previewEditSequenceVideoRetime(const QVariantMap& baseline, const QVariantMap& values) const;
    Q_INVOKABLE bool applyEditSequenceVideoRetime(const QVariantMap& baseline, const QVariantMap& values, const QString& confirmation);
    Q_INVOKABLE QVariantMap editSequenceVideoTransitions(const QVariantMap& baseline) const;
    Q_INVOKABLE QVariantMap newEditSequenceVideoTransition(const QVariantMap& baseline) const;
    Q_INVOKABLE QVariantMap previewEditSequenceVideoTransitions(const QVariantMap& baseline, const QVariantMap& values) const;
    Q_INVOKABLE bool applyEditSequenceVideoTransitions(const QVariantMap& baseline, const QVariantMap& values, const QString& confirmation);
    Q_INVOKABLE QVariantMap newEditSequenceVideoEffect(const QVariantMap& baseline, const QString& clipId, const QString& kind) const;
    Q_INVOKABLE QVariantMap previewEditSequenceVideoEffects(const QVariantMap& baseline, const QVariantMap& values) const;
    Q_INVOKABLE bool applyEditSequenceVideoEffects(const QVariantMap& baseline, const QVariantMap& values, const QString& confirmation);
    Q_INVOKABLE QVariantMap previewEditSequenceFineEdit(const QVariantMap& baseline, const QVariantMap& values) const;
    Q_INVOKABLE bool applyEditSequenceFineEdit(const QVariantMap& baseline, const QVariantMap& values, const QString& confirmation);
    Q_INVOKABLE QVariantMap editSequenceCutItems(const QVariantMap& baseline) const;
    Q_INVOKABLE QVariantMap previewEditSequenceCut(const QVariantMap& baseline, const QVariantMap& values) const;
    Q_INVOKABLE bool applyEditSequenceCut(const QVariantMap& baseline, const QVariantMap& values, const QString& confirmation);
    Q_INVOKABLE bool saveEditSequenceGraphic(const QVariantMap& baseline, const QString& trackId, const QString& clipId, const QVariantMap& values);
    Q_INVOKABLE QVariantMap editGraphicAnimation(const QVariantMap& baseline, const QString& clipId) const;
    Q_INVOKABLE QVariantMap changeGraphicAnimation(const QVariantMap& baseline, const QVariantMap& values, const QVariantMap& edit) const;
    Q_INVOKABLE QVariantMap previewGraphicAnimation(const QVariantMap& baseline, const QVariantMap& values) const;
    Q_INVOKABLE bool applyGraphicAnimation(const QVariantMap& baseline, const QVariantMap& values, const QString& confirmation);
    Q_INVOKABLE QVariantMap editSequenceHistory(const QVariantMap& baseline) const;
    Q_INVOKABLE QVariantMap compareEditSequenceHistory(const QVariantMap& baseline, const QString& entryId) const;
    Q_INVOKABLE QVariantMap compareEditSequenceVersion(const QVariantMap& baseline, const QString& versionId) const;
    Q_INVOKABLE bool undoEditSequence(const QVariantMap& baseline);
    Q_INVOKABLE bool redoEditSequence(const QVariantMap& baseline);
    Q_INVOKABLE bool restoreEditSequenceHistory(const QVariantMap& baseline, const QString& entryId, bool confirmed);
    Q_INVOKABLE bool addEditSequenceTrack(const QVariantMap& baseline, const QString& type, const QString& name);
    Q_INVOKABLE bool changeEditSequenceTrack(const QVariantMap& baseline, const QString& trackId,
        const QString& name, bool enabled, int direction = 0);
    Q_INVOKABLE bool removeEditSequenceTrack(const QVariantMap& baseline, const QString& trackId, bool confirmed);
    Q_INVOKABLE bool changeEditSequenceClip(const QVariantMap& baseline, const QString& clipId, const QVariantMap& changes);
    Q_INVOKABLE bool removeEditSequenceClip(const QVariantMap& baseline, const QString& clipId, bool confirmed);
    Q_INVOKABLE QVariantMap editSequenceAnnotations(const QVariantMap& baseline) const;
    Q_INVOKABLE QVariantMap editSequenceGroups(const QVariantMap& baseline) const;
    Q_INVOKABLE bool saveEditSequenceGroup(const QVariantMap& baseline, const QString& groupId, const QVariantMap& values, bool confirmed);
    Q_INVOKABLE bool removeEditSequenceGroup(const QVariantMap& baseline, const QString& groupId, bool confirmed);
    Q_INVOKABLE QVariantMap previewReuseEditSequenceGroup(const QVariantMap& baseline, const QString& sourceVersionId, const QString& groupId, const QString& firstFrame) const;
    Q_INVOKABLE bool applyReuseEditSequenceGroup(const QVariantMap& baseline, const QString& sourceVersionId, const QString& groupId, const QString& firstFrame, bool confirmed);
    Q_INVOKABLE QVariantMap editSequenceOrigins(const QVariantMap& baseline, const QString& contentId) const;
    Q_INVOKABLE QVariantMap resolveEditSequenceOrigin(const QVariantMap& baseline, const QString& contentId, const QString& key) const;
    Q_INVOKABLE bool saveEditSequenceAnnotation(const QVariantMap& baseline, const QString& annotationId, const QVariantMap& values);
    Q_INVOKABLE bool removeEditSequenceAnnotation(const QVariantMap& baseline, const QString& annotationId, bool confirmed);
    Q_INVOKABLE QVariantMap editSequenceSubtitleInfo(const QVariantMap& baseline) const;
    Q_INVOKABLE bool bindEditSequenceSubtitles(const QVariantMap& baseline, const QString& bindingId, const QString& trackId,
        double sourceInMilliseconds, double sourceOutMilliseconds, double startSample);
    Q_INVOKABLE bool removeEditSequenceSubtitleBinding(const QVariantMap& baseline, const QString& bindingId, bool confirmed);
    Q_INVOKABLE bool changeEditSequenceSubtitlePresentation(const QVariantMap& baseline, const QString& bindingId, bool visible, int direction);
    Q_INVOKABLE QVariantMap editSequenceSubtitleStyle(const QVariantMap& baseline, const QString& bindingId) const;
    Q_INVOKABLE QVariantMap changeSequenceSubtitleAnimation(const QVariantMap& baseline, const QVariantMap& values, const QVariantMap& edit) const;
    Q_INVOKABLE QVariantMap previewSequenceSubtitleStyle(const QVariantMap& baseline, const QVariantMap& values) const;
    Q_INVOKABLE bool applySequenceSubtitleStyle(const QVariantMap& baseline, const QVariantMap& values, const QString& confirmation);
    bool captureEditSequence(const QVariantMap& baseline, ProjectInfo* project, ProjectDraft* draft, QString* error) const;
    // 后台来源核验完成后回到主线程调用；调用方不能修改版本归属或旧修订。
    bool appendEditSequenceClip(const QVariantMap& baseline, const QString& trackId, const SequenceVideoClip& clip);
    bool appendEditSequenceClip(const QVariantMap& baseline, const QString& trackId, const SequenceAudioClip& clip);
    QVariantList shotWorkflowStatuses() const;
    QVariantList visualReferences() const;
    QVariantList scriptVersions() const;
    QVariantMap qualityReport() const;
    QVariantList storyImpacts() const;
    QVariantList aiGenerationTasks() const;
    bool aiGenerationBusy() const;
    // 由生成控制器登记实际请求；持久化的 running 记录不代表仍有网络任务。
    void setAiGenerationActive(QObject* source, bool active);
    QVariantList documentImports() const;
    QVariantMap scriptImportTarget() const;
    QVariantList scriptImportTargets() const;
    bool commitScriptImport(const documents::ScriptImport& input, QString* error);
    Q_INVOKABLE QVariantList scriptExportChoices() const;
    QVariantMap scriptExportSnapshot(const QVariantMap& options, QString* error) const;
    Q_INVOKABLE QUrl importedSourceUrl(const QString& importId);
    Q_INVOKABLE bool restoreImportedSource(const QString& projectId, const QString& importId,
                                           const QUrl& source);
    bool scriptTextEditable() const;
    QVariantList bibleItems() const;
    QVariantList voiceProfiles() const;
    QVariantList voiceAuthorizations() const;
    Q_INVOKABLE QVariantMap voiceAuthorizationSnapshot(const QString& id = QString()) const;
    Q_INVOKABLE bool saveVoiceAuthorization(const QVariantMap& baseline, const QVariantMap& terms);
    Q_INVOKABLE bool confirmVoiceAuthorization(const QVariantMap& baseline, bool explicitlyConfirmed);
    Q_INVOKABLE bool revokeVoiceAuthorization(const QVariantMap& baseline, const QString& reason);
    Q_INVOKABLE bool linkVoiceAuthorizationAsset(const QVariantMap& baseline, const QString& assetId, bool remove = false);
    Q_INVOKABLE QVariantMap checkVoiceAuthorization(const QString& id, const QString& purpose, bool commercial) const;
    QVariantList subtitleTracks() const;
    Q_INVOKABLE QVariantMap subtitleTrackSnapshot(const QString& trackId) const;
    Q_INVOKABLE bool createSubtitleTrack(const QString& language);
    Q_INVOKABLE bool createSubtitleFromDialogue(const QVariantMap& baseline);
    Q_INVOKABLE bool importSubtitleTrack(const QString& path, const QString& language, const QString& format);
    Q_INVOKABLE bool exportSubtitleTrack(const QString& trackId, const QString& path, const QString& format);
    Q_INVOKABLE bool createSubtitleSegment(const QVariantMap& baseline, const QVariantMap& values);
    Q_INVOKABLE bool saveSubtitleSegment(const QVariantMap& baseline, const QString& segmentId, const QVariantMap& values, bool confirm = false);
    Q_INVOKABLE bool splitSubtitleSegment(const QVariantMap& baseline, const QString& segmentId,
                                          qint64 splitMilliseconds, const QString& firstText, const QString& secondText);
    Q_INVOKABLE bool mergeSubtitleWithNext(const QVariantMap& baseline, const QString& segmentId, const QString& mergedText);
    Q_INVOKABLE bool reorderSubtitleSegment(const QVariantMap& baseline, const QString& segmentId, int direction);
    Q_INVOKABLE bool removeSubtitleSegment(const QVariantMap& baseline, const QString& segmentId);
    QVariantList soundCues() const;
    Q_INVOKABLE QVariantMap soundCueSnapshot(const QString& cueId = QString()) const;
    Q_INVOKABLE bool saveSoundCue(const QVariantMap& baseline, const QVariantMap& edits);
    Q_INVOKABLE bool removeSoundCue(const QVariantMap& baseline);
    Q_INVOKABLE bool editSoundCandidate(const QVariantMap& baseline, const QString& candidateId, const QVariantMap& edits);
    Q_INVOKABLE bool removeSoundCandidate(const QVariantMap& baseline, const QString& candidateId);
    bool appendSoundRecording(const QVariantMap& baseline, const MediaAssetDraft& asset, const media::WaveAudioInfo& format,
        const QString& title, const QString& source, const QString& rights, const QString& evidence);
    Q_INVOKABLE QVariantMap soundMixSnapshot(const QString& language, const QString& sceneId = QString(), const QString& shotId = QString()) const;
    QVariantList dialogueLines() const;
    QVariantList dialogueSourceChoices() const;
    Q_INVOKABLE QVariantMap newDialogueSnapshot(const QString& blockId = QString(), const QString& versionId = QString(), const QString& originalId = QString()) const;
    Q_INVOKABLE QVariantMap dialogueLineSnapshot(const QString& lineId) const;
    Q_INVOKABLE bool saveDialogueLine(const QVariantMap& baseline, const QVariantMap& values, bool acknowledgeSource = false);
    Q_INVOKABLE bool setDialogueTranslationStatus(const QVariantMap& baseline, const QString& status);
    Q_INVOKABLE QVariantMap dialogueTranslationFit(const QVariantMap& baseline, const QString& text, const QVariantMap& settings) const;
    Q_INVOKABLE bool removeDialogueLine(const QVariantMap& baseline);
    Q_INVOKABLE QVariantMap dialogueSpeechPlanSnapshot(const QString& lineId) const;
    Q_INVOKABLE bool saveDialogueSpeechPlan(const QVariantMap& baseline, const QVariantMap& plan);
    bool audioIoBusy() const;
    bool beginAudioIo();
    void endAudioIo();
    Q_INVOKABLE QVariantMap dialogueAudioSnapshot(const QString& lineId) const;
    bool appendDialogueRecording(const QVariantMap& baseline, const MediaAssetDraft& asset, const media::WaveAudioInfo& format,
                                 const QString& title, const QString& sourceDescription, const QString& rightsStatus, const QString& rightsEvidence,
                                 const QVariantMap& generation = {});
    Q_INVOKABLE bool editDialogueAudio(const QVariantMap& baseline, const QString& candidateId, const QVariantMap& edits);
    Q_INVOKABLE bool removeDialogueAudio(const QVariantMap& baseline, const QString& candidateId);
    Q_INVOKABLE QVariantMap dialogueAudioReview(const QString& language) const;
    Q_INVOKABLE QVariantMap dialogueMediaLinkStatus(const QString& lineId, const QString& candidateId) const;
    bool saveDialogueMediaLink(const QVariantMap& baseline, const QString& candidateId, const QVariantMap& link);
    Q_INVOKABLE QVariantMap voiceProfileSnapshot(const QString& characterId, const QString& language, bool episodeOnly) const;
    Q_INVOKABLE bool saveVoiceProfile(const QVariantMap& baseline, const QVariantMap& settings, bool restoreInherited = false);
    Q_INVOKABLE QVariantMap dialogueVoiceSelectionSnapshot(const QString& lineId, const QString& candidateId, bool episodeOnly) const;
    Q_INVOKABLE bool saveDialogueVoiceSelection(const QVariantMap& baseline);
    Q_INVOKABLE bool clearVoiceSelection(const QVariantMap& baseline);
    QVariantList projectHistory() const;
    QVariantList trustAssets() const;
    Q_INVOKABLE QVariantMap trustAssetSnapshot(const QString& key) const;
    Q_INVOKABLE bool saveTrustRights(const QVariantMap& baseline, const QVariantMap& values);
    Q_INVOKABLE bool acknowledgeTrustAsset(const QVariantMap& baseline);
    Q_INVOKABLE QVariantMap trustHistory(const QString& key = {}, int offset = 0) const;
    QObject* credentialInspector() const;
    bool saveTrustCredential(const QVariantMap& baseline, const QVariantMap& result);
    Q_INVOKABLE QVariantMap trustRiskWorkspace() const;
    Q_INVOKABLE bool saveTrustRiskRules(const QVariantMap& baseline, const QVariantList& rules);
    Q_INVOKABLE QVariantMap runTrustRiskReview();
    Q_INVOKABLE bool reviewTrustRisk(const QVariantMap& baseline, const QString& findingId, const QString& status, const QString& reason);
    QVariantList externalSendRecords() const;
    Q_INVOKABLE QVariantMap previewSendRecordCleanup(const QStringList& taskIds) const;
    Q_INVOKABLE bool clearSendRecords(const QVariantMap& baseline, bool explicitlyConfirmed);
    QVariantList episodeHistory() const;
    QVariantList storyboardVersions() const;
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
    Q_INVOKABLE bool previewPackageRestore(const QUrl& packageDirectory, const QUrl& destination,
                                           const QString& name);
    Q_INVOKABLE bool startPackageRestorePreview(const QUrl& packageDirectory, const QUrl& destination,
                                                const QString& name);
    Q_INVOKABLE bool confirmPackageRestore();
    Q_INVOKABLE bool startPackageRestore();
    Q_INVOKABLE bool cancelPackageRestore();
    Q_INVOKABLE void cancelPackageRestorePreview();
    Q_INVOKABLE bool previewProjectPackage(const QUrl& parentDirectory, const QVariantMap& options);
    Q_INVOKABLE QStringList projectPackageLanguages() const;
    Q_INVOKABLE QVariantList projectPackageSequences() const;
    Q_INVOKABLE QVariantMap deliveryReviewWorkspace(const QVariantMap& baseline, const QVariantMap& target) const;
    Q_INVOKABLE QVariantMap runDeliveryReview(const QVariantMap& baseline, const QVariantMap& target);
    QVariantMap deliveryPreferences() const;
    bool saveDeliveryPreferences(const QVariantMap& preferences);
    Q_INVOKABLE bool reviewDeliveryFinding(const QVariantMap& baseline, const QVariantMap& target,
        const QString& recordId, const QString& findingId, const QString& status, const QString& reason);
    Q_INVOKABLE bool startProjectPackagePreview(const QUrl& parentDirectory, const QVariantMap& options);
    Q_INVOKABLE bool confirmProjectPackage();
    Q_INVOKABLE bool startProjectPackage();
    Q_INVOKABLE bool cancelProjectPackage();
    Q_INVOKABLE void cancelProjectPackagePreview();
    Q_INVOKABLE bool duplicateProject(const QString& projectPath);
    Q_INVOKABLE bool startProjectDuplicate(const QString& projectPath);
    Q_INVOKABLE bool cancelProjectDuplicate();
    Q_INVOKABLE bool setProjectArchived(const QString& projectPath, bool archived);
    Q_INVOKABLE bool previewProjectRemoval(const QString& projectPath);
    Q_INVOKABLE bool startRemovalPreview(const QString& projectPath);
    Q_INVOKABLE bool cancelRemovalPreview();
    Q_INVOKABLE void cancelProjectRemoval();
    Q_INVOKABLE bool backupProjectBeforeRemoval(const QString& parentDirectory);
    Q_INVOKABLE bool startRemovalBackup(const QUrl& parentDirectory);
    Q_INVOKABLE bool cancelRemovalBackup();
    Q_INVOKABLE bool confirmProjectRemoval();
    Q_INVOKABLE bool startProjectRemoval();
    Q_INVOKABLE bool cancelProjectRemovalTask();
    Q_INVOKABLE bool selectEpisode(const QString& episodeId);
    Q_INVOKABLE bool createEpisode(const QString& title);
    Q_INVOKABLE bool renameEpisode(const QString& episodeId, const QString& title);
    Q_INVOKABLE bool duplicateEpisode(const QString& episodeId);
    Q_INVOKABLE QVariantMap storyStructureSnapshot() const;
    Q_INVOKABLE QVariantMap previewStoryStructure(const QVariantMap& baseline,
        const QString& operation, const QString& targetId, const QString& boundaryId);
    Q_INVOKABLE bool applyStoryStructure(const QVariantMap& baseline,
        const QString& operation, const QString& targetId, const QString& boundaryId);
    Q_INVOKABLE bool removeEpisode(const QString& episodeId);
    Q_INVOKABLE bool moveEpisode(const QString& episodeId, int direction);
    Q_INVOKABLE bool createScene();
    Q_INVOKABLE QVariantMap sceneDetailsSnapshot(const QString& sceneId) const;
    Q_INVOKABLE QVariantMap sceneExtractionSuggestions(const QVariantMap& baseline);
    Q_INVOKABLE QVariantMap unassignedSceneExtractionPreview() const;
    Q_INVOKABLE bool applyUnassignedSceneExtraction(const QVariantMap& preview, const QVariantList& titles);
    Q_INVOKABLE QVariantMap sceneImpactSnapshot(const QString& impactId) const;
    Q_INVOKABLE bool keepSceneImpactValues(const QVariantMap& baseline);
    Q_INVOKABLE bool updateSceneBreakdown(const QVariantMap& baseline, const QVariantMap& breakdown);
    Q_INVOKABLE bool updateSceneDetails(const QVariantMap& baseline, const QVariantMap& breakdown, const QVariantList& references);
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
    Q_INVOKABLE bool updateShotDesign(const QString& projectId, const QString& episodeId,
                                      const QVariantMap& baseline, const QString& description,
                                      const QVariantMap& design);
    Q_INVOKABLE QVariantMap storyboardVersionBaseline() const;
    Q_INVOKABLE bool createStoryboardVersion(const QVariantMap& baseline, const QString& title);
    Q_INVOKABLE QVariantMap previewStoryboardVersion(const QVariantMap& baseline,
                                                     const QString& versionId) const;
    Q_INVOKABLE bool restoreStoryboardVersion(const QVariantMap& baseline,
                                              const QString& versionId);
    Q_INVOKABLE bool saveShotDesignCandidate(const QString& projectId, const QString& episodeId,
                                             const QVariantMap& baseline, const QString& title,
                                             const QString& description, const QVariantMap& design);
    Q_INVOKABLE bool setShotDesignCandidateRejected(const QString& projectId, const QString& episodeId,
                                                    const QVariantMap& baseline,
                                                    const QString& candidateId, bool rejected);
    Q_INVOKABLE bool adoptShotDesignCandidate(const QString& projectId, const QString& episodeId,
                                              const QVariantMap& baseline,
                                              const QString& candidateId);
    Q_INVOKABLE bool moveShot(const QString& shotId, int direction);
    Q_INVOKABLE bool setShotWorkflowStatus(const QString& projectId, const QString& episodeId,
                                           const QVariantMap& baseline, const QString& status);
    Q_INVOKABLE bool setShotScene(const QString& shotId, const QString& sceneId);
    Q_INVOKABLE bool updateShot(const QString& shotId,
                                const QString& title,
                                const QString& description);
    Q_INVOKABLE bool setShotScriptBlock(const QString& shotId,
                                        const QString& blockId,
                                        bool linked);
    Q_INVOKABLE bool setShotBibleReference(const QString& shotId,
                                           const QString& itemId,
                                           bool linked);
    Q_INVOKABLE bool importShotMediaAsset(const QString& shotId,
                                          const QString& mediaType,
                                          const QUrl& source,
                                          const QString& usage);
    Q_INVOKABLE QVariantList importShotMediaAssets(const QString& shotId, const QString& mediaType,
        const QList<QUrl>& sources, const QString& usage);
    Q_INVOKABLE bool setShotMediaAsset(const QString& shotId,
                                       const QString& assetId,
                                       const QString& usage,
                                       bool linked);
    Q_INVOKABLE bool setShotContentStatus(const QString& shotId, const QString& status);
    Q_INVOKABLE bool removeShot(const QString& shotId);
    Q_INVOKABLE bool createVisualReference(const QString& sceneId);
    Q_INVOKABLE QVariantMap visualReferenceSnapshot(const QString& referenceId) const;
    Q_INVOKABLE QVariantMap visualGenerationSnapshot(const QString& referenceId,
                                                     const QVariantMap& contextOptions) const;
    Q_INVOKABLE bool importVisualImage(const QVariantMap& baseline, const QUrl& source, const QVariantMap& metadata);
    Q_INVOKABLE bool updateVisualImage(const QVariantMap& baseline, const QString& assetId, const QVariantMap& metadata);
    Q_INVOKABLE bool removeVisualImage(const QVariantMap& baseline, const QString& assetId);
    Q_INVOKABLE bool recoverVisualImage(const QVariantMap& baseline, const QString& assetId, const QUrl& source);
    Q_INVOKABLE bool adoptVisualImage(const QVariantMap& baseline, const QString& assetId);
    Q_INVOKABLE QUrl visualImageUrl(const QString& referenceId, const QString& assetId) const;
    QList<QByteArray> visualGenerationReferenceImages(const QString& referenceId,
                                                      const QStringList& assetIds,
                                                      QString* error) const;
    bool saveAiImageCandidates(const QString& taskId, const QList<QByteArray>& images,
                               const QVariantMap& usage, QString* error);
    bool saveAiVideoCandidates(const QString& taskId,
                               const QList<ai::AiVideoCandidatePayload>& candidates,
                               QString* error);
    Q_INVOKABLE QVariantList aiVideoCandidates(const QString& taskId) const;
    Q_INVOKABLE QVariantMap aiVideoCandidateContextFreshness(const QString& taskId) const;
    Q_INVOKABLE QVariantMap videoGenerationSnapshot(const QString& shotId,
                                                     const QVariantMap& options) const;
    Q_INVOKABLE QVariantList videoGenerationReferenceOptions() const;
    QList<ai::AiVideoReference> videoGenerationReferences(const QStringList& assetIds,
                                                         QString* error) const;
    Q_INVOKABLE QUrl aiVideoCandidateUrl(const QString& taskId,
                                         const QString& candidateId) const;
    Q_INVOKABLE bool setAiVideoCandidateReviewStatus(const QString& taskId,
                                                     const QString& candidateId,
                                                     const QString& reviewStatus);
    Q_INVOKABLE bool setAiVideoCandidatePartialReference(const QString& taskId,
                                                         const QString& candidateId,
                                                         const QStringList& aspectKeys,
                                                         const QString& guidance);
    Q_INVOKABLE bool setAiVideoCandidateContinuityReview(const QString& taskId,
                                                         const QString& candidateId,
                                                         const QString& reason);
    Q_INVOKABLE bool updateVisualReference(const QString& referenceId,
                                           const QString& title,
                                           const QString& description,
                                           const QString& usage);
    Q_INVOKABLE bool setVisualReferenceShot(const QString& referenceId,
                                            const QString& shotId,
                                            bool linked);
    Q_INVOKABLE bool splitVisualReferenceForShot(const QString& referenceId,
                                                const QString& shotId);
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
    Q_INVOKABLE bool runStoryboardCheck(const QString& projectId, const QString& scopeType,
                                        const QString& targetId);
    Q_INVOKABLE bool setQualityFindingStatus(const QString& findingId,
                                             const QString& status);
    Q_INVOKABLE QVariantMap sequenceFindingReviewStatuses(const QStringList& findingIds) const;
    Q_INVOKABLE QVariantMap recordSequenceReviewRun(const QVariantMap& baseline, qint64 firstFrame, qint64 endFrame,
        const QVariantList& findings, const QVariantMap& analysis);
    Q_INVOKABLE QVariantMap sequenceReviewWorkspace(const QVariantMap& baseline) const;
    Q_INVOKABLE bool setSequenceFindingReviewStatus(const QVariantMap& baseline,
                                                     const QString& findingId,
                                                     const QString& status,
                                                     const QString& reason = QString());
    Q_INVOKABLE bool setQualityFindingIntentional(const QString& projectId,
                                                  const QVariantMap& baseline,
                                                  const QString& reason);
    Q_INVOKABLE bool setStoryImpactIntentional(const QString& impactId,
                                               bool intentional,
                                               const QString& reason = QString());
    Q_INVOKABLE bool setStoryImpactReviewed(const QString& impactId, bool reviewed);
    Q_INVOKABLE QVariantMap aiContextSnapshot(const QString& targetType,
                                              const QString& targetId,
                                              bool includeBrief,
                                              bool includeBible,
                                              bool includeScript) const;
    Q_INVOKABLE QVariantMap aiStoryboardTargetSnapshot(const QString& targetType,
                                                       const QString& targetId) const;
    Q_INVOKABLE QVariantList aiStoryboardTargetOptions() const;
    Q_INVOKABLE QString prepareAiTask(const QVariantMap& values);
    Q_INVOKABLE QVariantList prepareAiVideoTaskBatch(const QVariantList& taskValues);
    Q_INVOKABLE bool updateAiVideoBatchStatus(const QString& batchTaskId,
                                               const QString& status,
                                               const QString& message = QString());
    Q_INVOKABLE QVariantMap aiTask(const QString& taskId) const;
    Q_INVOKABLE bool updateAiTaskRequest(const QString& taskId,
                                         const QString& systemInstruction,
                                         const QString& requestText);
    Q_INVOKABLE bool updateVideoTaskManifest(const QString& taskId,
                                              const QJsonObject& manifest);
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
    Q_INVOKABLE bool acceptAiStoryboardCandidates(const QString& taskId,
                                                  const QString& candidatesJson);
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
    void audioIoChanged();
    void audioPlaybackRequested(QObject* owner);
    void libraryChanged();
    void projectDuplicateChanged();
    void projectRemovalPreviewChanged();
    void projectRemovalChanged();
    void removalPreviewChanged();
    void removalBackupChanged();
    void projectPackagePreviewChanged();
    void packageRestorePreviewChanged();
    void packageRestorePreviewTaskChanged();
    void packageRestoreChanged();
    void packageCreateChanged();
    void packagePreviewChanged();
    void projectChanged();
    void episodeChanged();
    void saveStatusChanged();
    void draftChanged();
    void historyChanged();
    void qualityReportChanged();
    void storyImpactsChanged();
    void aiGenerationTasksChanged();
    void aiGenerationActivityChanged();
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

    void initializePackageRestoreJob();
    void initializeProjectDuplicateJob();
    void initializePackageRestorePreviewJob();
    bool preparePackageRestorePreview(const QUrl& packageDirectory, const QUrl& destination,
                                       QString* source, QString* targetRoot);
    void initializePackageCreateJob();
    void initializePackagePreviewJob();
    void initializeRemovalBackupJob();
    void initializeRemovalPreviewJob();
    void initializeProjectRemovalJob(platform::TrashOperation trashOperation);
    bool preparePackagePreview(const QUrl& parentDirectory, QString* canonicalParent);
    bool ensureNoPackageTask();
    bool ensureNoAiGeneration();
    bool commitAudioDraft(ProjectDraft&& candidate, const QString& message, const SequenceHistoryMove* historyMove = nullptr);
    bool moveEditSequenceHistory(const QVariantMap& baseline, bool redo);
    bool commitEditSequence(const QVariantMap& baseline, EditSequenceDraft candidate, const QString& message, bool restoreLocks = false);
    bool updateVoiceSelection(const QVariantMap& baseline, const QVariantMap& selection);
    void setError(const QString& message);
    void setOperationMessage(const QString& message);
    void setSaveState(SaveState state);
    void saveDraftNow();
    EpisodeDraft* selectedEpisode();
    const EpisodeDraft* selectedEpisode() const;
    void markDraftChanged();
    bool refreshQualityCheck();
    void refreshHistory();
    void refreshStoryImpacts();
    bool canReviewSceneImpact(const QString& impactId);
    void invalidateConfirmation(EpisodeDraft* episode = nullptr);
    void invalidateBibleReferences(const QString& itemId);
    bool persistDraftImmediately(QString* errorMessage = nullptr);
    bool saveAiTaskCandidateVersions(const QString& taskId,
                                    int candidateIndex,
                                    bool allCandidates);
    AiGenerationTaskDraft* findAiTask(const QString& taskId);
    const AiGenerationTaskDraft* findAiTask(const QString& taskId) const;

    ProjectRepository m_repository;
    QHash<QObject*, QMetaObject::Connection> m_activeAiGenerators;
    bool m_audioIoBusy = false;
    ProjectPackageJob* m_projectDuplicateJob = nullptr;
    QVariantList m_projects;
    QVariantMap m_projectRemovalPreview;
    ProjectPackageJob* m_projectRemovalJob = nullptr;
    ProjectPackageJob* m_removalPreviewJob = nullptr;
    QVariantMap m_removalPreviewContext;
    QString m_removalPreviewError;
    ProjectPackageJob* m_removalBackupJob = nullptr;
    QVariantMap m_removalBackupContext;
    QString m_removalLibraryRoot;
    bool m_removalBackupNeedsReview = false;
    QVariantMap m_projectPackagePreview;
    QVariantMap m_packageRestorePreview;
    ProjectPackageJob* m_packageRestorePreviewJob = nullptr;
    QVariantMap m_packageRestorePreviewContext;
    QString m_packageRestorePreviewError;
    ProjectPackageJob* m_packageRestoreJob = nullptr;
    ProjectPackageJob* m_packageCreateJob = nullptr;
    ProjectPackageJob* m_packagePreviewJob = nullptr;
    QVariantMap m_packagePreviewContext;
    QVariantMap m_packagePreviewOptions;
    QString m_packagePreviewError;
    bool m_packageCreateInvalidated = false;
    QVariantMap m_projectPackageOptions;
    QStringList m_libraryIssues;
    QString m_errorMessage;
    QString m_operationMessage;
    ProjectDraft m_draft;
    quint64 m_structureRevision = 0;
    QString m_selectedEpisodeId;
    QVariantList m_projectHistory;
    QVariantList m_episodeHistory;
    QVariantList m_storyboardVersions;
    QVariantMap m_qualityReport;
    QVariantList m_storyImpacts;
    SaveState m_saveState = SaveState::Closed;
    QTimer m_autosaveTimer;
};

} // 命名空间 sceneforge::project
