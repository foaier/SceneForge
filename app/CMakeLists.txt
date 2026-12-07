cmake_minimum_required(VERSION 3.21)

project(SceneForge VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Network Quick QuickControls2 Sql)

qt_add_executable(SceneForge WIN32
    src/main.cpp
)

add_library(sceneforge_core STATIC
    src/media/frametime.h
    src/media/frametime.cpp
    src/project/editsequence.h
    src/project/editsequence.cpp
    src/project/sequencesubtitles.cpp
    src/project/sequencesubtitlemigration.cpp
    src/project/editsequencechanges.cpp
    src/project/editsequencecodec.h
    src/project/editsequencecodec.cpp
    src/project/editsequencestore.h
    src/project/editsequencestore.cpp
    src/project/editsequencestructure.h
    src/project/editsequencestructure.cpp
    src/project/sequenceinputs.h
    src/project/sequenceinputs.cpp
    src/media/sequenceassetsnapshot.h
    src/media/sequenceassetsnapshot.cpp
    src/platform/mediatemporarydirectory.h
    src/platform/mediatemporarydirectory.cpp
    src/media/mediatemporarycleanupcontroller.h
    src/media/mediatemporarycleanupcontroller.cpp
    src/platform/directorywriteprobe.cpp
    src/platform/directorywriteprobe.h
    src/platform/trash.cpp
    src/platform/trash.h
    src/project/projectpackageinspection.cpp
    src/project/projectpackageinspection.h
    src/project/projectcontrollerpackages.cpp
    src/project/projectcontrollerremoval.cpp
    src/project/projectcontrollerduplicate.cpp
    src/project/projectcontrollershots.cpp
    src/project/projectcontrolleraistoryboard.cpp
    src/project/projectcontrollerscenes.cpp
    src/project/projectcontrollerscenereview.cpp
    src/project/projectcontrollerstructure.cpp
    src/project/projectcontrollersceneextraction.cpp
    src/project/sceneextraction.cpp
    src/project/sceneextraction.h
    src/project/visualasset.cpp
    src/project/visualasset.h
    src/project/shotmediaasset.cpp
    src/project/shotmediaasset.h
    src/project/projectcontrollermediaassets.cpp
    src/project/projectcontrollervideocandidates.cpp
    src/project/projectcontrollervideocontext.cpp
    src/project/projectcontrollervideotasks.cpp
    src/project/projectcontrollervisualassets.cpp
    src/project/storystructureedit.cpp
    src/project/storyimpactlocations.cpp
    src/project/storystructureedit.h
    src/project/scenescriptchanges.cpp
    src/project/scenescriptchanges.h
    src/project/scenebreakdown.cpp
    src/project/scenebreakdown.h
    src/project/voiceprofile.cpp
    src/project/voiceauthorization.cpp
    src/project/voiceauthorization.h
    src/project/voiceauthorizationstore.cpp
    src/project/voiceauthorizationstore.h
    src/project/projectcontrollervoiceauthorizations.cpp
    src/project/voiceprofile.h
    src/project/voiceprofilestore.cpp
    src/project/voiceprofilestore.h
    src/project/projectcontrollervoiceprofiles.cpp
    src/project/dialogueline.cpp
    src/project/dialogueline.h
    src/project/dialoguelinestore.cpp
    src/project/dialoguelinestore.h
    src/project/projectcontrollerdialogue.cpp
    src/project/audioclip.cpp
    src/project/audioclip.h
    src/project/subtitletrack.cpp
    src/project/subtitletrack.h
    src/project/subtitletrackstore.cpp
    src/project/subtitletrackstore.h
    src/project/projectcontrollersubtitles.cpp
    src/project/projectcontrollersequences.cpp
    src/project/projectcontrollersequenceedits.cpp
    src/project/projectcontrollersequencesubtitles.cpp
    src/project/sequencesourcechoices.cpp
    src/project/sequencesourcechoices.h
    src/project/soundcue.cpp
    src/project/soundcue.h
    src/project/soundcuestore.cpp
    src/project/soundcuestore.h
    src/project/projectcontrollersoundcues.cpp
    src/project/soundmixplan.cpp
    src/project/soundmixplan.h
    src/media/pcmsample.cpp
    src/media/pcmsample.h
    src/media/pcmresampler.cpp
    src/media/pcmresampler.h
    src/media/pcmmixer.cpp
    src/media/pcmmixer.h
    src/media/pcmmixrenderer.cpp
    src/media/pcmmixrenderer.h
    src/media/soundmixpreviewcontroller.cpp
    src/media/soundmixpreviewcontroller.h
    src/media/soundmixpreviewjob.cpp
    src/media/soundmixpreviewjob.h
    src/media/soundmixsubtitles.cpp
    src/media/soundmixsubtitles.h
    src/media/soundmixjob.cpp
    src/media/soundmixjob.h
    src/media/soundmixfile.cpp
    src/media/soundmixfile.h
    src/media/soundaudiocontroller.cpp
    src/media/soundaudiocontroller.h
    src/project/dialogueaudio.cpp
    src/project/dialoguemedialink.cpp
    src/project/dialoguemedialink.h
    src/project/dialoguemedialinkmigration.cpp
    src/project/audioformatmigration.cpp
    src/project/audioformatmigration.h
    src/project/projectcontrollerdialoguemedia.cpp
    src/project/dialogueaudio.h
    src/project/dialogueaudioreview.cpp
    src/project/dialogueaudioreview.h
    src/project/projectcontrollerdialogueaudio.cpp
    src/media/waveaudio.cpp
    src/media/audiodecodesnapshot.cpp
    src/media/audiodecodesnapshot.h
    src/platform/nativeaudiodecoder.cpp
    src/platform/nativeaudiodecoder.h
    src/platform/nativevideoreader.cpp
    src/platform/nativevideoreader.h
    src/platform/nativevideoframes.cpp
    src/platform/nativevideoframes.h
    src/platform/nativevideoframecopy.cpp
    src/platform/nativevideoframecopy.h
    src/platform/nativevideotiming.cpp
    src/platform/nativevideotiming.h
    src/media/subtitlecues.cpp
    src/media/subtitlecues.h
    src/media/verifiedmediasnapshot.cpp
    src/media/verifiedmediasnapshot.h
    src/media/dialoguepreviewcontroller.cpp
    src/media/subtitlepreviewcontext.cpp
    src/media/subtitlepreviewcontext.h
    src/media/dialoguepreviewcontroller.h
    src/media/dialoguepreviewjob.cpp
    src/media/dialoguepreviewjob.h
    src/media/previewframemailbox.h
    src/media/videopreviewcache.cpp
    src/media/videopreviewcache.h
    src/media/dialoguemediacontext.cpp
    src/media/dialoguemediacontext.h
    src/media/dialoguemediabatchplan.cpp
    src/media/formalsubtitlebatchplan.cpp
    src/media/dialoguemediabatchplan.h
    src/media/dialoguemediabatchjob.cpp
    src/media/dialoguemediabatchjob.h
    src/media/dialoguemediabatchcontroller.cpp
    src/media/dialoguemediabatchcontroller.h
    src/media/dialoguemediacheckjob.cpp
    src/media/dialoguemediacheckjob.h
    src/media/dialoguemediacheckcontroller.cpp
    src/media/dialoguemediacheckcontroller.h
    src/media/waveaudio.h
    src/media/dialogueaudiojob.cpp
    src/media/dialogueaudiojob.h
    src/media/dialogueaudiocontroller.cpp
    src/media/dialoguecandidate.h
    src/media/dialoguecandidate.cpp
    src/media/speechplan.h
    src/media/speechplan.cpp
    src/media/pcmsignalanalysis.h
    src/media/pcmsignalanalysis.cpp
    src/media/audiosignalcheckjob.h
    src/media/audiosignalcheckjob.cpp
    src/media/audiosignalcheckcontroller.h
    src/media/audiosignalcheckcontroller.cpp
    src/media/dialogueaudiocontroller.h
    src/platform/nativespeech.cpp
    src/platform/nativespeech.h
    src/project/speechprovenance.cpp
    src/project/speechprovenance.h
    src/project/speechselection.cpp
    src/project/speechselection.h
    src/project/voiceselectionmigration.cpp
    src/project/voiceselectionmigration.h
    src/project/dialoguemixsettings.h
    src/project/dialoguemixsettings.cpp
    src/project/dialoguemixmigration.h
    src/project/dialoguemixmigration.cpp
    src/project/projectcontrollervoiceselection.cpp
    src/project/projectcontrollerspeechplan.cpp
    src/media/speechsettings.cpp
    src/media/speechsettings.h
    src/media/speechgenerationjob.cpp
    src/media/speechgenerationjob.h
    src/media/speechgenerationcontroller.cpp
    src/media/speechgenerationcontroller.h
    src/media/speechbatchcontroller.cpp
    src/media/speechbatchcontroller.h
    src/platform/pcmaudiostream.cpp
    src/platform/pcmaudiostream.h
    src/media/waveassetio.cpp
    src/media/waveassetio.h
    src/media/wavestreamjob.cpp
    src/media/wavestreamjob.h
    src/platform/pcmaudiooutput.cpp
    src/platform/pcmaudiooutput.h
    src/project/scenebiblereferences.cpp
    src/project/scenebiblereferences.h
    src/project/scenereferencestore.cpp
    src/project/scenereferencestore.h
    src/project/sceneimpactanalyzer.cpp
    src/project/sceneimpactanalyzer.h
    src/project/projectcontrollerquality.cpp
    src/project/qualityreviewstore.cpp
    src/project/qualityreviewstore.h
    src/project/shotdesign.cpp
    src/project/shotdesign.h
    src/project/shotdesigncandidate.cpp
    src/project/shotdesigncandidate.h
    src/project/shotworkflow.cpp
    src/project/shotworkflow.h
    src/project/projectcontrollerpackagerestore.cpp
    src/project/projectpackagemanifest.cpp
    src/project/projectpackagemanifest.h
    src/project/projectpackagerestorepreview.cpp
    src/project/projectpackagerestorepreview.h
    src/project/projectpackagecontrol.h
    src/project/projectpackagejob.cpp
    src/project/projectpackagejob.h
    src/documents/writers/fountainwriter.cpp
    src/documents/writers/fdxwriter.cpp
    src/documents/writers/fountainwriter.h
    src/documents/exportdocument.cpp
    src/documents/exportdocument.h
    src/documents/documentexportcontroller.cpp
    src/documents/documentexportcontroller.h
    src/documents/exportfilepublisher.cpp
    src/documents/exportfilepublisher.h
    src/project/scriptexportbuilder.cpp
    src/project/scriptexportbuilder.h
    src/project/projectcontrollerexports.cpp
    src/documents/documentimport.h
    src/documents/documentimportcontroller.cpp
    src/documents/documentimportcontroller.h
    src/documents/documentimportdrafts.cpp
    src/documents/documentimportplan.cpp
    src/documents/importdraftstore.cpp
    src/documents/importdraftstore.h
    src/documents/documentimportstore.cpp
    src/documents/documentimportstore.h
    src/documents/importreviewmodel.cpp
    src/documents/importreviewmodel.h
    src/documents/importstructuresuggestions.cpp
    src/documents/importstructuresuggestions.h
    src/documents/importsourcearchive.cpp
    src/documents/importsourcearchive.h
    src/project/scriptimportapplier.cpp
    src/project/scriptimportapplier.h
    src/project/projectcontrollerimports.cpp
    src/project/projectimportcreator.cpp
    src/project/projectimportcreator.h
    src/ai/aigenerationcontroller.cpp
    src/ai/aigenerationcontroller.h
    src/ai/aiimagegenerationcontroller.cpp
    src/ai/aiimagegenerationcontroller.h
    src/ai/aivideogenerationcontroller.cpp
    src/ai/aivideorequestsummary.cpp
    src/ai/aivideobatchcontroller.cpp
    src/ai/aivideogenerationcontroller.h
    src/ai/aivideorequestsummary.h
    src/ai/aiimageserviceadapter.cpp
    src/ai/aiimageserviceadapter.h
    src/ai/aiserviceprofile.cpp
    src/ai/aiserviceprofile.h
    src/ai/aitextserviceadapter.cpp
    src/ai/aitextserviceadapter.h
    src/ai/aisettingscontroller.cpp
    src/ai/aisettingscontroller.h
    src/ai/aivideogenerationcontract.cpp
    src/ai/aivideogenerationcontract.h
    src/ai/aivideotaskrecordcodec.cpp
    src/ai/aivideotaskrecordcodec.h
    src/ai/aicredentialstore.h
    src/project/biblecatalog.cpp
    src/project/biblecatalog.h
    src/project/aibiblecandidateapplier.cpp
    src/project/aibiblecandidateapplier.h
    src/project/aibibleupdatecandidateapplier.cpp
    src/project/aibibleupdatecandidateapplier.h
    src/project/aibatchscriptcandidateapplier.cpp
    src/project/aibatchscriptcandidateapplier.h
    src/project/aiprojectscriptcandidateapplier.cpp
    src/project/aiprojectscriptcandidateapplier.h
    src/project/scriptcatalog.cpp
    src/project/scriptcatalog.h
    src/project/scriptcandidatecodec.cpp
    src/project/scriptcandidatecodec.h
    src/project/projectcontroller.cpp
    src/project/projectcontroller.h
    src/project/projectrepository.cpp
    src/project/projectrepository.h
    src/project/projectpackageservice.cpp
    src/project/projectpackageservice.h
    src/project/projectdraft.h
    src/project/projectinfo.h
    src/project/projectlifecycleservice.cpp
    src/project/projectlifecycleservice.h
    src/project/qualityanalyzer.cpp
    src/project/qualityanalyzer.h
    src/project/durationtarget.cpp
    src/project/durationtarget.h
    src/project/qualityfinding.cpp
    src/project/qualityfinding.h
    src/project/storyboardanalyzer.cpp
    src/project/storyboardanalyzer.h
    src/project/continuityanalyzer.cpp
    src/project/continuityanalyzer.h
    src/project/storyimpactanalyzer.cpp
    src/project/storyimpactanalyzer.h
    src/project/mediaimpactcontext.cpp
    src/project/mediaimpactcontext.h
    src/platform/librarypathvalidator.cpp
    src/platform/librarypathvalidator.h
    src/platform/windowscredentialstore.cpp
    src/platform/windowscredentialstore.h
)

target_link_libraries(sceneforge_core
    PUBLIC
        Qt6::Core
        Qt6::Network
        Qt6::Gui
        Qt6::Sql
)

if(WIN32)
    target_link_libraries(sceneforge_core PUBLIC sapi Advapi32 Winmm mfplat mfreadwrite mfuuid ole32)
endif()

qt_add_qml_module(SceneForge
    URI SceneForge
    VERSION 1.0
    QML_FILES
        qml/FocusNavigation.js
        qml/ProjectRemovalDialog.qml
        qml/ProjectDuplicateDialog.qml
        qml/ShotDesignDialog.qml
        qml/ShotboardVersionsPanel.qml
        qml/ShotWorkflowControl.qml
        qml/ShotAssociationsPanel.qml
        qml/SceneDetailsDialog.qml
        qml/VoiceProfileDialog.qml
        qml/VoiceAuthorizationDialog.qml
        qml/DialogueManagerDialog.qml
        qml/SubtitleManagerDialog.qml
        qml/SubtitleSegmentDialog.qml
        qml/DialogueEditorDialog.qml
        qml/AudioCandidateDialog.qml
        qml/SoundManagerDialog.qml
        qml/SoundMixDialog.qml
        qml/SoundMixPreviewDialog.qml
        qml/SequenceManagerDialog.qml
        qml/SequencePreviewDialog.qml
        qml/SequenceSubtitleDialog.qml
        qml/SequenceClipDialog.qml
        qml/NativeSpeechDialog.qml
        qml/VoiceSelectionDialog.qml
        qml/SpeechPlanDialog.qml
        qml/SpeechPlanSummary.js
        qml/AudioSignalCheckDialog.qml
        qml/MediaTemporaryCleanupDialog.qml
        qml/NativeSpeechBatchDialog.qml
        qml/DialogueAudioDialog.qml
        qml/DialoguePreviewDialog.qml
        qml/DialogueMediaBatchDialog.qml
        qml/DialogueMediaCheckDialog.qml
        qml/DialogueAudioReviewDialog.qml
        qml/SceneReviewDialog.qml
        qml/StoryStructureDialog.qml
        qml/SceneExtractionDialog.qml
        qml/VisualAssetsDialog.qml
        qml/VisualReferenceSplitDialog.qml
        qml/ImageGenerationDialog.qml
        qml/VideoGenerationDialog.qml
        qml/VideoContextSources.qml
        qml/VideoCandidateReviewDialog.qml
        qml/SceneBibleReferences.qml
        qml/StoryboardDurationReport.qml
        qml/StoryboardCheckControls.qml
        qml/QualityIntentionalDialog.qml
        qml/ImportSourceRecoveryDialog.qml
        qml/ProjectPackageDialog.qml
        qml/ProjectPackageRestoreDialog.qml
        qml/DocumentExportDialog.qml
        qml/DocumentImportPlanDialog.qml
        qml/ImportStructureDialog.qml
        qml/ImportDraftsDialog.qml
        qml/DocumentImportDialog.qml
        qml/AiGenerationDialog.qml
        qml/AiServiceSettingsDialog.qml
        qml/Main.qml
)

target_link_libraries(SceneForge
    PRIVATE
        Qt6::Quick
        Qt6::QuickControls2
        sceneforge_core
)

include(CTest)
include(cmake/MediaProbe.cmake)
include(cmake/SequenceEngine.cmake)
include(cmake/DocumentWorker.cmake)
include(cmake/DocumentExport.cmake)
if(BUILD_TESTING)
    find_package(Qt6 REQUIRED COMPONENTS QuickTest)
    qt_add_executable(ImportStructureTests tests/importstructuretests.cpp)
    target_link_libraries(ImportStructureTests PRIVATE sceneforge_core)
    target_compile_definitions(ImportStructureTests PRIVATE DOCUMENT_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/prototypes/document-format-probe/fixtures")
    add_dependencies(ImportStructureTests SceneForgeDocumentWorker)
    add_test(NAME ImportStructureTests COMMAND ImportStructureTests)
    set_tests_properties(ImportStructureTests PROPERTIES TIMEOUT 60
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    if(WIN32)
        qt_add_executable(ProjectPermissionTests tests/projectpermissiontests.cpp)
        target_link_libraries(ProjectPermissionTests PRIVATE sceneforge_core)
        add_test(NAME ProjectPermissionTests COMMAND ProjectPermissionTests)
        set_tests_properties(ProjectPermissionTests PROPERTIES TIMEOUT 60
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    endif()
    qt_add_executable(ProjectRecoveryTests tests/projectrecoverytests.cpp)
    target_link_libraries(ProjectRecoveryTests PRIVATE sceneforge_core)
    add_test(NAME ProjectRecoveryTests COMMAND ProjectRecoveryTests)
    set_tests_properties(ProjectRecoveryTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(VisualAssetTests tests/visualassettests.cpp)
    target_link_libraries(VisualAssetTests PRIVATE sceneforge_core)
    add_test(NAME VisualAssetTests COMMAND VisualAssetTests)
    set_tests_properties(VisualAssetTests PROPERTIES TIMEOUT 60
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(SceneExtractionTests tests/sceneextractiontests.cpp)
    target_link_libraries(SceneExtractionTests PRIVATE sceneforge_core)
    add_test(NAME SceneExtractionTests COMMAND SceneExtractionTests)
    set_tests_properties(SceneExtractionTests PROPERTIES TIMEOUT 60
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(StoryStructureTests tests/storystructuretests.cpp)
    target_link_libraries(StoryStructureTests PRIVATE sceneforge_core)
    add_test(NAME StoryStructureTests COMMAND StoryStructureTests)
    set_tests_properties(StoryStructureTests PROPERTIES TIMEOUT 60
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(SceneReviewTests tests/scenereviewtests.cpp)
    target_link_libraries(SceneReviewTests PRIVATE sceneforge_core)
    add_test(NAME SceneReviewTests COMMAND SceneReviewTests)
    set_tests_properties(SceneReviewTests PROPERTIES TIMEOUT 60
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")

    qt_add_executable(SceneReferenceTests tests/scenereferencetests.cpp)
    target_link_libraries(SceneReferenceTests PRIVATE sceneforge_core)
    add_test(NAME SceneReferenceTests COMMAND SceneReferenceTests)
    set_tests_properties(SceneReferenceTests PROPERTIES TIMEOUT 60
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")

    qt_add_executable(SceneDetailsTests tests/scenedetailstests.cpp)
    target_link_libraries(SceneDetailsTests PRIVATE sceneforge_core)
    add_test(NAME SceneDetailsTests COMMAND SceneDetailsTests)
    set_tests_properties(SceneDetailsTests PROPERTIES TIMEOUT 60
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")

    qt_add_executable(QualityReviewTests tests/qualityreviewtests.cpp)
    target_link_libraries(QualityReviewTests PRIVATE sceneforge_core)
    add_test(NAME QualityReviewTests COMMAND QualityReviewTests)
    set_tests_properties(QualityReviewTests PROPERTIES TIMEOUT 60
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(StoryboardScopeTests tests/storyboardscopetests.cpp)
    target_link_libraries(StoryboardScopeTests PRIVATE sceneforge_core)
    add_test(NAME StoryboardScopeTests COMMAND StoryboardScopeTests)

    qt_add_executable(ContinuityAnalyzerTests
        tests/continuityanalyzertests.cpp
    )
    target_link_libraries(ContinuityAnalyzerTests PRIVATE sceneforge_core Qt6::Core)
    add_test(NAME ContinuityAnalyzerTests COMMAND ContinuityAnalyzerTests)
    set_tests_properties(StoryboardScopeTests PROPERTIES TIMEOUT 60
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(StoryboardAnalysisTests tests/storyboardanalysistests.cpp)
    target_link_libraries(StoryboardAnalysisTests PRIVATE sceneforge_core)
    add_test(NAME StoryboardAnalysisTests COMMAND StoryboardAnalysisTests)
    set_tests_properties(StoryboardAnalysisTests PROPERTIES TIMEOUT 60
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(ShotDesignTests tests/shotdesigntests.cpp)
    target_link_libraries(ShotDesignTests PRIVATE sceneforge_core)
    add_test(NAME ShotDesignTests COMMAND ShotDesignTests)
    set_tests_properties(ShotDesignTests PROPERTIES TIMEOUT 60
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(ShotMediaAssetTests tests/shotmediaassettests.cpp)
    target_link_libraries(ShotMediaAssetTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME ShotMediaAssetTests COMMAND ShotMediaAssetTests)
    set_tests_properties(ShotMediaAssetTests PROPERTIES TIMEOUT 90
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(ProjectDuplicateTests tests/projectduplicatetests.cpp)
    target_link_libraries(ProjectDuplicateTests PRIVATE sceneforge_core)
    add_test(NAME ProjectDuplicateTests COMMAND ProjectDuplicateTests)
    set_tests_properties(ProjectDuplicateTests PROPERTIES TIMEOUT 90
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(ProjectRemovalTests tests/projectremovaltests.cpp)
    target_link_libraries(ProjectRemovalTests PRIVATE sceneforge_core)
    add_test(NAME ProjectRemovalTests COMMAND ProjectRemovalTests)
    set_tests_properties(ProjectRemovalTests PROPERTIES TIMEOUT 60
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(ProjectPackageRestorePreviewTests tests/projectpackagerestorepreviewtests.cpp)
    target_link_libraries(ProjectPackageRestorePreviewTests PRIVATE sceneforge_core)
    add_test(NAME ProjectPackageRestorePreviewTests COMMAND ProjectPackageRestorePreviewTests)
    set_tests_properties(ProjectPackageRestorePreviewTests PROPERTIES TIMEOUT 60
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(RemovalPreviewTests tests/removalpreviewtests.cpp)
    target_link_libraries(RemovalPreviewTests PRIVATE sceneforge_core)
    add_test(NAME RemovalPreviewTests COMMAND RemovalPreviewTests)
    set_tests_properties(RemovalPreviewTests PROPERTIES TIMEOUT 60
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(RemovalBackupTests tests/removalbackuptests.cpp)
    target_link_libraries(RemovalBackupTests PRIVATE sceneforge_core)
    add_test(NAME RemovalBackupTests COMMAND RemovalBackupTests)
    set_tests_properties(RemovalBackupTests PROPERTIES TIMEOUT 60
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(ProjectPackagePreviewTests tests/projectpackagepreviewtests.cpp)
    target_link_libraries(ProjectPackagePreviewTests PRIVATE sceneforge_core)
    add_dependencies(ProjectPackagePreviewTests SceneForgeDocumentWorker)
    add_test(NAME ProjectPackagePreviewTests COMMAND ProjectPackagePreviewTests)
    set_tests_properties(ProjectPackagePreviewTests PROPERTIES TIMEOUT 60
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(ProjectPackageCreateTests tests/projectpackagecreatetests.cpp)
    target_link_libraries(ProjectPackageCreateTests PRIVATE sceneforge_core)
    add_test(NAME ProjectPackageCreateTests COMMAND ProjectPackageCreateTests)
    set_tests_properties(ProjectPackageCreateTests PROPERTIES TIMEOUT 60
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(ProjectPackageRestoreTests tests/projectpackagerestoretests.cpp)
    target_link_libraries(ProjectPackageRestoreTests PRIVATE sceneforge_core)
    add_test(NAME ProjectPackageRestoreTests COMMAND ProjectPackageRestoreTests)
    set_tests_properties(ProjectPackageRestoreTests PROPERTIES TIMEOUT 60
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(ProjectPackageTests tests/projectpackagetests.cpp)
    target_link_libraries(ProjectPackageTests PRIVATE sceneforge_core)
    add_dependencies(ProjectPackageTests SceneForgeDocumentWorker)
    add_test(NAME ProjectPackageTests COMMAND ProjectPackageTests)
    set_tests_properties(ProjectPackageTests PROPERTIES TIMEOUT 60
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(FountainExchangeTests
        prototypes/fountain-exchange-probe/fountainexchangetests.cpp
        src/documents/readers/fountainreader.cpp)
    target_link_libraries(FountainExchangeTests PRIVATE sceneforge_core)
    add_test(NAME FountainExchangeTests COMMAND FountainExchangeTests
        "${CMAKE_CURRENT_SOURCE_DIR}/prototypes/document-format-probe/fixtures/fountain/representative.fountain"
        "${CMAKE_CURRENT_BINARY_DIR}/fountain-test-samples")
    set_tests_properties(FountainExchangeTests PROPERTIES TIMEOUT 30
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(DocumentExportTests tests/documentexporttests.cpp)
    target_link_libraries(DocumentExportTests PRIVATE sceneforge_core)
    add_dependencies(DocumentExportTests SceneForgeExportWorker SceneForgeDocumentWorker)
    add_test(NAME DocumentExportTests COMMAND DocumentExportTests)
    set_tests_properties(DocumentExportTests PROPERTIES TIMEOUT 90
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")

    qt_add_executable(DocumentImportTests tests/documentimporttests.cpp)
    target_link_libraries(DocumentImportTests PRIVATE sceneforge_core)
    target_compile_definitions(DocumentImportTests PRIVATE DOCUMENT_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/prototypes/document-format-probe/fixtures")
    add_dependencies(DocumentImportTests SceneForgeDocumentWorker)
    add_test(NAME DocumentImportTests COMMAND DocumentImportTests)
    set_tests_properties(DocumentImportTests PROPERTIES TIMEOUT 90
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")

    qt_add_executable(ProjectStorageTests
        tests/projectstoragetests.cpp
    )
    target_link_libraries(ProjectStorageTests
        PRIVATE
            sceneforge_core
            Qt6::Core
            Qt6::Sql
    )
    add_test(NAME ProjectStorageTests COMMAND ProjectStorageTests)

    qt_add_executable(AiSettingsTests
        tests/aisettings_tests.cpp
    )
    target_link_libraries(AiSettingsTests
        PRIVATE
            sceneforge_core
            Qt6::Core
    )
    add_test(NAME AiSettingsTests COMMAND AiSettingsTests)

    qt_add_executable(AiTextAdapterTests
        tests/aitextadapter_tests.cpp
    )
    target_link_libraries(AiTextAdapterTests
        PRIVATE
            sceneforge_core
            Qt6::Core
            Qt6::Network
    )
    add_test(NAME AiTextAdapterTests COMMAND AiTextAdapterTests)

    qt_add_executable(AiImageGenerationTests
        tests/aiimagegenerationtests.cpp
    )
    target_link_libraries(AiImageGenerationTests
        PRIVATE sceneforge_core Qt6::Core Qt6::Network Qt6::Gui)
    add_test(NAME AiImageGenerationTests COMMAND AiImageGenerationTests)
    set_tests_properties(AiImageGenerationTests PROPERTIES TIMEOUT 45
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")

    qt_add_executable(AiVideoContractTests tests/aivideocontracttests.cpp)
    qt_add_executable(VoiceProfileTests tests/voiceprofiletests.cpp)
    qt_add_executable(VoiceAuthorizationTests tests/voiceauthorizationtests.cpp)
    target_link_libraries(VoiceAuthorizationTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME VoiceAuthorizationTests COMMAND VoiceAuthorizationTests)
    set_tests_properties(VoiceAuthorizationTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(EditSequenceTests tests/editsequencetests.cpp)
    qt_add_executable(SequenceSubtitleTests tests/sequencesubtitletests.cpp)
    target_link_libraries(SequenceSubtitleTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME SequenceSubtitleTests COMMAND SequenceSubtitleTests)
    set_tests_properties(SequenceSubtitleTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    target_link_libraries(EditSequenceTests PRIVATE sceneforge_core Qt6::Core)
    add_test(NAME EditSequenceTests COMMAND EditSequenceTests)
    set_tests_properties(EditSequenceTests PROPERTIES TIMEOUT 30
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(EditSequenceStorageTests tests/editsequencestoragetests.cpp)
    target_link_libraries(EditSequenceStorageTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME EditSequenceStorageTests COMMAND EditSequenceStorageTests)
    set_tests_properties(EditSequenceStorageTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(SequenceAssetSnapshotTests tests/sequenceassetsnapshottests.cpp)
    target_link_libraries(SequenceAssetSnapshotTests PRIVATE sceneforge_core Qt6::Core)
    add_test(NAME SequenceAssetSnapshotTests COMMAND SequenceAssetSnapshotTests)
    set_tests_properties(SequenceAssetSnapshotTests PROPERTIES TIMEOUT 60
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(SubtitleTrackTests tests/subtitletracktests.cpp)
    target_link_libraries(SubtitleTrackTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME SubtitleTrackTests COMMAND SubtitleTrackTests)
    set_tests_properties(SubtitleTrackTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(DialogueLineTests tests/dialoguelinetests.cpp)
    qt_add_executable(WaveStreamTests tests/wavestreamtests.cpp)
    qt_add_executable(SoundMixPreviewTests tests/soundmixpreviewtests.cpp tests/videofixture.cpp)
    target_link_libraries(SoundMixPreviewTests PRIVATE sceneforge_core Qt6::Core Qt6::Gui)
    add_test(NAME SoundMixPreviewTests COMMAND SoundMixPreviewTests)
    set_tests_properties(SoundMixPreviewTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(DialoguePreviewTests tests/dialoguepreviewtests.cpp tests/videofixture.cpp)
    target_link_libraries(DialoguePreviewTests PRIVATE sceneforge_core Qt6::Core Qt6::Gui)
    add_test(NAME DialoguePreviewTests COMMAND DialoguePreviewTests)
    set_tests_properties(DialoguePreviewTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(NativePreviewTests tests/nativepreviewtests.cpp tests/videofixture.cpp)
    target_link_libraries(NativePreviewTests PRIVATE sceneforge_core Qt6::Core Qt6::Gui)
    add_test(NAME NativePreviewTests COMMAND NativePreviewTests)
    set_tests_properties(NativePreviewTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(MediaTimingTests tests/mediatimingtests.cpp tests/videofixture.cpp)
    qt_add_executable(DialogueMediaCheckTests tests/dialoguemediachecktests.cpp tests/videofixture.cpp)
    qt_add_executable(DialogueMediaBatchTests tests/dialoguemediabatchtests.cpp tests/videofixture.cpp)
    target_link_libraries(DialogueMediaBatchTests PRIVATE sceneforge_core Qt6::Core)
    add_test(NAME DialogueMediaBatchTests COMMAND DialogueMediaBatchTests)
    set_tests_properties(DialogueMediaBatchTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(DialogueMediaLinkTests tests/dialoguemedialinktests.cpp tests/videofixture.cpp)
    target_link_libraries(DialogueMediaLinkTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME DialogueMediaLinkTests COMMAND DialogueMediaLinkTests)
    set_tests_properties(DialogueMediaLinkTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    target_link_libraries(DialogueMediaCheckTests PRIVATE sceneforge_core Qt6::Core)
    add_test(NAME DialogueMediaCheckTests COMMAND DialogueMediaCheckTests)
    set_tests_properties(DialogueMediaCheckTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    target_link_libraries(MediaTimingTests PRIVATE sceneforge_core Qt6::Core)
    add_test(NAME MediaTimingTests COMMAND MediaTimingTests)
    set_tests_properties(MediaTimingTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(NativeRecordingTests tests/nativerecordingtests.cpp prototypes/native-audio-probe/encodedfixture.cpp)
    target_link_libraries(NativeRecordingTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME NativeRecordingTests COMMAND NativeRecordingTests)
    set_tests_properties(NativeRecordingTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    target_link_libraries(WaveStreamTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME WaveStreamTests COMMAND WaveStreamTests)
    set_tests_properties(WaveStreamTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(SoundCueTests tests/soundcuetests.cpp)
    qt_add_executable(PcmResamplerTests tests/pcmresamplertests.cpp)
    qt_add_executable(PcmFormatTests tests/pcmformattests.cpp)
    qt_add_executable(HighResolutionAudioTests tests/highresolutionaudiotests.cpp)
    qt_add_executable(SpeechGenerationTests tests/speechgenerationtests.cpp)
    qt_add_executable(SpeechBatchTests tests/speechbatchtests.cpp)
    qt_add_executable(VoiceSelectionTests tests/voiceselectiontests.cpp)
    qt_add_executable(SpeechPlanTests tests/speechplantests.cpp)
    qt_add_executable(AudioSignalCheckTests tests/audiosignalchecktests.cpp)
    qt_add_executable(MediaTemporaryTests tests/mediatemporarytests.cpp)
    qt_add_executable(DialogueMixTests tests/dialoguemixtests.cpp)
    target_link_libraries(DialogueMixTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME DialogueMixTests COMMAND DialogueMixTests)
    set_tests_properties(DialogueMixTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    target_link_libraries(MediaTemporaryTests PRIVATE sceneforge_core Qt6::Core)
    add_test(NAME MediaTemporaryTests COMMAND MediaTemporaryTests)
    set_tests_properties(MediaTemporaryTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(AudioSignalBatchTests tests/audiosignalbatchtests.cpp)
    target_link_libraries(AudioSignalBatchTests PRIVATE sceneforge_core Qt6::Core)
    add_test(NAME AudioSignalBatchTests COMMAND AudioSignalBatchTests)
    set_tests_properties(AudioSignalBatchTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    target_link_libraries(AudioSignalCheckTests PRIVATE sceneforge_core Qt6::Core)
    add_test(NAME AudioSignalCheckTests COMMAND AudioSignalCheckTests)
    set_tests_properties(AudioSignalCheckTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    target_link_libraries(SpeechPlanTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME SpeechPlanTests COMMAND SpeechPlanTests)
    set_tests_properties(SpeechPlanTests PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    target_link_libraries(VoiceSelectionTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME VoiceSelectionTests COMMAND VoiceSelectionTests)
    set_tests_properties(VoiceSelectionTests PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    target_link_libraries(SpeechBatchTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME SpeechBatchTests COMMAND SpeechBatchTests)
    set_tests_properties(SpeechBatchTests PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    target_link_libraries(SpeechGenerationTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME SpeechGenerationTests COMMAND SpeechGenerationTests)
    set_tests_properties(SpeechGenerationTests PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    target_link_libraries(HighResolutionAudioTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME HighResolutionAudioTests COMMAND HighResolutionAudioTests)
    set_tests_properties(HighResolutionAudioTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    target_link_libraries(PcmFormatTests PRIVATE sceneforge_core Qt6::Core)
    add_test(NAME PcmFormatTests COMMAND PcmFormatTests)
    set_tests_properties(PcmFormatTests PROPERTIES TIMEOUT 60
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    target_link_libraries(PcmResamplerTests PRIVATE sceneforge_core Qt6::Core)
    add_test(NAME PcmResamplerTests COMMAND PcmResamplerTests)
    set_tests_properties(PcmResamplerTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(StreamingMixTests tests/streamingmixtests.cpp)
    target_link_libraries(StreamingMixTests PRIVATE sceneforge_core Qt6::Core)
    add_test(NAME StreamingMixTests COMMAND StreamingMixTests)
    set_tests_properties(StreamingMixTests PROPERTIES TIMEOUT 180
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    target_link_libraries(SoundCueTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME SoundCueTests COMMAND SoundCueTests)
    set_tests_properties(SoundCueTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(PcmMixTests prototypes/audio-mix-probe/mixtests.cpp)
    target_link_libraries(PcmMixTests PRIVATE sceneforge_core Qt6::Core)
    add_test(NAME PcmMixTests COMMAND PcmMixTests)
    set_tests_properties(PcmMixTests PROPERTIES TIMEOUT 60
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(DialogueAudioTests tests/dialogueaudiotests.cpp)
    target_link_libraries(DialogueAudioTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME DialogueAudioTests COMMAND DialogueAudioTests)
    set_tests_properties(DialogueAudioTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    target_link_libraries(DialogueLineTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME DialogueLineTests COMMAND DialogueLineTests)
    set_tests_properties(DialogueLineTests PROPERTIES TIMEOUT 90
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    target_link_libraries(VoiceProfileTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME VoiceProfileTests COMMAND VoiceProfileTests)
    set_tests_properties(VoiceProfileTests PROPERTIES TIMEOUT 90
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")

    target_link_libraries(AiVideoContractTests PRIVATE sceneforge_core Qt6::Core)
    add_test(NAME AiVideoContractTests COMMAND AiVideoContractTests)

    qt_add_executable(AiVideoProjectTests tests/aivideoprojecttests.cpp)
    target_link_libraries(AiVideoProjectTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME AiVideoProjectTests COMMAND AiVideoProjectTests)
    set_tests_properties(AiVideoProjectTests PROPERTIES TIMEOUT 90
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")

    qt_add_executable(AiVideoGenerationControllerTests
        tests/aivideogenerationcontrollertests.cpp)
    target_link_libraries(AiVideoGenerationControllerTests
        PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME AiVideoGenerationControllerTests COMMAND AiVideoGenerationControllerTests)
    set_tests_properties(AiVideoGenerationControllerTests PROPERTIES TIMEOUT 45
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")

    qt_add_executable(AiBatchScriptCandidateTests
        tests/aibatchscriptcandidate_tests.cpp
    )
    target_link_libraries(AiBatchScriptCandidateTests
        PRIVATE
            sceneforge_core
            Qt6::Core
            Qt6::Sql
    )
    add_test(NAME AiBatchScriptCandidateTests COMMAND AiBatchScriptCandidateTests)

    qt_add_executable(AiStoryboardCandidateTests
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/aistoryboardcandidatetests.cpp
    )
    target_link_libraries(AiStoryboardCandidateTests PRIVATE sceneforge_core Qt6::Core)
    add_test(NAME AiStoryboardCandidateTests COMMAND AiStoryboardCandidateTests)

    qt_add_executable(ProjectUiTests
        tests/videofixture.cpp
        tests/projectuitests.cpp
        tests/projectremovaltestbackend.h
        tests/nativefiledialogdriver.h
        tests/nativeaccessibilityprobe.h
    )
    target_link_libraries(ProjectUiTests
        PRIVATE
            sceneforge_core
            sceneforge_sequence_ui
            Qt6::Quick
            Qt6::QuickControls2
            Qt6::QuickTest
    )
    target_compile_definitions(ProjectUiTests
        PRIVATE
            QUICK_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/qml"
    )
    add_test(NAME ProjectUiTests COMMAND ProjectUiTests -o "${CMAKE_CURRENT_BINARY_DIR}/project-ui-results.txt,txt")
    add_dependencies(ProjectUiTests SceneForgeDocumentWorker SceneForgeExportWorker DocumentExportTests)
    if(TARGET SceneForgeMediaProbeWorker)
        add_dependencies(ProjectUiTests SceneForgeMediaProbeWorker)
    endif()
    if(TARGET SceneForgePictureWorker)
        add_dependencies(ProjectUiTests SceneForgePictureWorker SceneForgeSequenceWorker)
    endif()
    set_tests_properties(ProjectUiTests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
    )
endif()
