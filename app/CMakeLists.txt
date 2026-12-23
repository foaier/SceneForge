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

if(WIN32)
    target_sources(SceneForge PRIVATE resources/SceneForge.rc)
    set_source_files_properties(resources/SceneForge.rc PROPERTIES
        INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/resources"
        OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/resources/SceneForge.ico"
    )
endif()

add_library(sceneforge_core STATIC
    src/media/frametime.h
    src/media/frametime.cpp
    src/media/frameratemapping.cpp
    src/media/retimedframe.cpp
    src/media/frameboundary.cpp
    src/media/timecode.h
    src/media/timecode.cpp
    src/media/audioenvelope.cpp
    src/project/sequenceaudioeffect.cpp
    src/project/sequenceaudioeffectcodec.cpp
    src/project/sequenceaudioautomation.cpp
    src/project/sequenceaudioautomationcodec.cpp
    src/project/sequenceaudioautomationplan.cpp
    src/project/projectcontrollersequenceaudioautomation.cpp
    src/project/editsequence.h
    src/project/editsequence.cpp
    src/project/sequencegraphic.cpp
    src/project/sequencegraphiccodec.cpp
    src/project/sequencegraphictiming.cpp
    src/project/graphicanimation.cpp
    src/project/graphicanimationcodec.cpp
    src/project/projectcontrollergraphicanimation.cpp
    src/project/projectcontrollersequencegraphics.cpp
    src/project/editsequenceformat.cpp
    src/project/editsequencetiming.cpp
    src/project/sequencewindow.cpp
    src/project/sequencewindowcodec.cpp
    src/project/sequenceformatmigration.cpp
    src/project/sequencesubtitles.cpp
    src/project/sequencesubtitlestyle.cpp
    src/project/sequencesubtitlestylecodec.cpp
    src/project/sequencesubtitleoverlays.cpp
    src/project/projectcontrollersequencesubtitlestyle.cpp
    src/media/sequencesubtitlerender.cpp
    src/media/sequencesubtitleoverlaycodec.cpp
    src/project/sequencesubtitlepresentation.cpp
    src/project/sequencesubtitlemigration.cpp
    src/project/editsequencechanges.cpp
    src/project/editsequencecodec.h
    src/project/editsequencecodec.cpp
    src/project/editsequencehistory.h
    src/project/editsequencehistory.cpp
    src/project/editsequencehistorycodec.cpp
    src/project/editsequencediff.h
    src/project/editsequencediff.cpp
    src/project/editsequencehistorystore.h
    src/project/editsequencehistorystore.cpp
    src/project/editsequencestore.h
    src/project/editsequencestore.cpp
    src/project/editsequencestructure.h
    src/project/editsequencestructure.cpp
    src/project/sequenceinputs.h
    src/project/sequenceinputs.cpp
    src/project/sequenceimageinputs.cpp
    src/media/sequenceassetsnapshot.h
    src/media/sequenceassetsnapshot.cpp
    src/media/verifiedvisualsnapshot.cpp
    src/media/stillimage.cpp
    src/media/sequenceimagerender.cpp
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
    src/project/projectcontrollersequenceposition.cpp
    src/project/projectcontrollersequencehistory.cpp
    src/project/projectcontrollersequenceformat.cpp
    src/project/projectcontrollersequenceannotations.cpp
    src/project/projectcontrollersequenceorigins.cpp
    src/project/sequenceorigins.cpp
    src/project/sequencegroups.cpp
    src/project/sequencelocks.cpp
    src/project/projectcontrollersequencelocks.cpp
    src/project/sequencemove.cpp
    src/project/sequencesync.cpp
    src/project/sequencesyncpoint.cpp
    src/project/sequencesynctime.cpp
    src/project/sequencesyncplan.cpp
    src/project/sequencesynccodec.cpp
    src/project/projectcontrollersequencesync.cpp
    src/project/sequenceproductionrecord.cpp
    src/project/sequenceproductioncodec.cpp
    src/project/sequenceproductioncontext.cpp
    src/project/sequenceproduction.cpp
    src/project/sequencemulticam.cpp
    src/project/sequencevideoeffect.cpp
    src/media/sequenceeffectrender.cpp
    src/media/colorgradeframe.cpp
    src/media/maskframe.cpp
    src/media/chromakeyframe.cpp
    src/media/framecolorsample.cpp
    src/media/blurframe.cpp
    src/media/sharpenframe.cpp
    src/media/grainframe.cpp
    src/media/styleframe.cpp
    src/media/sequencefilterrender.cpp
    src/project/sequencevideomask.cpp
    src/project/sequencevideomaskcodec.cpp
    src/project/maskgeometrycontroller.cpp
    src/project/sequenceeffectinputplan.cpp
    src/media/displayscopes.cpp
    src/media/displayscopesplot.cpp
    src/media/displayscopescontroller.cpp
    src/media/displayscopescontroller.h
    src/project/sequencevideoeffectcodec.cpp
    src/project/sequencevideoeffectplan.cpp
    src/project/sequencevideoretime.cpp
    src/project/sequencevideoretimecodec.cpp
    src/project/sequencevideoretimeplan.cpp
    src/project/projectcontrollersequencevideoretime.cpp
    src/project/sequencevideotransition.cpp
    src/project/sequencevideotransitioncodec.cpp
    src/project/sequencevideotransitionplan.cpp
    src/project/sequencetransitionedges.cpp
    src/project/projectcontrollersequencevideotransitions.cpp
    src/project/projectcontrollersequencevideoeffects.cpp
    src/project/sequencemulticamcodec.cpp
    src/project/sequencemulticamplan.cpp
    src/project/projectcontrollersequencemulticam.cpp
    src/project/projectcontrollersequenceproduction.cpp
    src/project/projectcontrollersequencemove.cpp
    src/project/sequencecut.cpp
    src/project/sequencecliprange.cpp
    src/project/sequenceassembly.cpp
    src/project/sequencehandles.cpp
    src/project/sequencesplice.cpp
    src/project/sequencefineedit.cpp
    src/project/projectcontrollersequencefineedit.cpp
    src/project/projectcontrollersequenceassembly.cpp
    src/project/projectcontrollersequencecut.cpp
    src/project/projectcontrollersequencegroups.cpp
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
    src/project/projectcontrollerdelivery.cpp
    src/project/trustcatalog.h
    src/project/trustcatalog.cpp
    src/project/trustassessment.cpp
    src/project/trustprovenance.cpp
    src/project/trustderivation.cpp
    src/project/trustpackage.cpp
    src/project/trustrecordstore.cpp
    src/project/projectcontrollertrust.cpp
    src/project/projectcontrollerprivacy.cpp
    src/project/trustriskrules.cpp
    src/project/trustlabelrules.cpp
    src/project/projectcontrollertrustrisk.cpp
    src/media/contentcredentials.cpp
    src/media/contentcredentials.h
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
    # Match QQmlEngine's built-in import path after moving the executable out
    # of its build tree; no filesystem qmldir is required to find Main.
    RESOURCE_PREFIX /qt/qml
    RESOURCES
        qml/icons/audio.svg
        qml/icons/book.svg
        qml/icons/brief.svg
        qml/icons/check.svg
        qml/icons/collapse.svg
        qml/icons/cut.svg
        qml/icons/dusk.svg
        qml/icons/episodes.svg
        qml/icons/export.svg
        qml/icons/folder.svg
        qml/icons/history.svg
        qml/icons/import.svg
        qml/icons/link.svg
        qml/icons/mark.svg
        qml/icons/overview.svg
        qml/icons/plus.svg
        qml/icons/return.svg
        qml/icons/scene.svg
        qml/icons/script.svg
        qml/icons/settings.svg
        qml/icons/shots.svg
        qml/icons/spark.svg
        qml/icons/tools.svg
        qml/icons/versions.svg
        qml/icons/voice.svg
        qml/Forge/qmldir
        qml/Forge/ApplicationWindow.qml
        qml/Forge/Button.qml
        qml/Forge/CheckBox.qml
        qml/Forge/ComboBox.qml
        qml/Forge/Dialog.qml
        qml/Forge/DialogButtonBox.qml
        qml/Forge/FieldSurface.qml
        qml/Forge/Frame.qml
        qml/Forge/GroupBox.qml
        qml/Forge/ItemDelegate.qml
        qml/Forge/Menu.qml
        qml/Forge/MenuItem.qml
        qml/Forge/ScrollBar.qml
        qml/Forge/ScrollView.qml
        qml/Forge/StudioPalette.qml
        qml/Forge/TabButton.qml
        qml/Forge/TextArea.qml
        qml/Forge/TextField.qml
        qml/Forge/Theme.qml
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
        qml/TrustRightsDialog.qml
        qml/PrivacyRecordsDialog.qml
        qml/TrustRiskDialog.qml
        qml/DialogueManagerDialog.qml
        qml/SubtitleManagerDialog.qml
        qml/SubtitleSegmentDialog.qml
        qml/DialogueEditorDialog.qml
        qml/AudioCandidateDialog.qml
        qml/SoundManagerDialog.qml
        qml/SoundMixDialog.qml
        qml/SoundMixPreviewDialog.qml
        qml/SequenceManagerDialog.qml
        qml/SequenceExportDialog.qml
        qml/SequenceHistoryDialog.qml
        qml/SequenceFormatDialog.qml
        qml/SequenceAnnotationsDialog.qml
        qml/SequenceAnnotationDialog.qml
        qml/SequenceOriginsDialog.qml
        qml/SequenceGroupsDialog.qml
        qml/SequenceLocksDialog.qml
        qml/SequenceMoveDialog.qml
        qml/SequenceSyncDialog.qml
        qml/SequenceMulticamDialog.qml
        qml/SequenceProductionDialog.qml
        qml/SequenceCutDialog.qml
        qml/SequenceAssemblyDialog.qml
        qml/SequenceFineEditDialog.qml
        qml/SequenceVideoEffectsDialog.qml
        qml/SequenceEffectReferencePanel.qml
        qml/SequenceMotionPanel.qml
        qml/SequenceMotionView.qml
        qml/SequenceChromaKeyEditor.qml
        qml/SequenceVideoRetimeDialog.qml
        qml/SequenceVideoTransitionsDialog.qml
        qml/SequenceEffectCurveEditor.qml
        qml/SequenceMaskEditor.qml
        qml/SequenceGraphicsDialog.qml
        qml/GraphicAnimationDialog.qml
        qml/SequenceSubtitleStyleDialog.qml
        qml/SequenceAudioAutomationDialog.qml
        qml/SequencePreviewDialog.qml
        qml/SequenceScopesPanel.qml
        qml/MediaSupportDialog.qml
        qml/MediaProcessingDialog.qml
        qml/VideoProxyDialog.qml
        qml/SequenceLimitedSourceDialog.qml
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
        qml/WorkspaceRail.qml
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
include(cmake/MediaNotices.cmake)
include(cmake/MotionAnalysis.cmake)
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
    # 精确帧率换算保持标准 C++，独立验证，不依赖作品存储或界面运行环境。
    add_executable(FrameRateMappingTests tests/frameratemappingtests.cpp
        src/media/frametime.cpp src/media/frameratemapping.cpp)
    set_target_properties(FrameRateMappingTests PROPERTIES AUTOMOC OFF)
    add_test(NAME FrameRateMappingTests COMMAND FrameRateMappingTests)
    set_tests_properties(FrameRateMappingTests PROPERTIES TIMEOUT 30)
    add_executable(ColorGradeFrameTests tests/colorgradeframetests.cpp src/media/colorgradeframe.cpp)
    add_executable(MaskFrameTests tests/maskframetests.cpp src/media/maskframe.cpp)
    set_target_properties(MaskFrameTests PROPERTIES AUTOMOC OFF)
    target_link_libraries(MaskFrameTests PRIVATE Qt6::Gui)
    target_compile_options(MaskFrameTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_test(NAME MaskFrameTests COMMAND MaskFrameTests)
    set_tests_properties(MaskFrameTests PROPERTIES TIMEOUT 30
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(SequenceVideoMaskTests tests/sequencevideomasktests.cpp src/project/sequencevideomask.cpp src/project/sequencevideomaskcodec.cpp src/media/maskframe.cpp)
    set_target_properties(SequenceVideoMaskTests PROPERTIES AUTOMOC OFF)
    target_link_libraries(SequenceVideoMaskTests PRIVATE Qt6::Gui)
    target_compile_options(SequenceVideoMaskTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_test(NAME SequenceVideoMaskTests COMMAND SequenceVideoMaskTests)
    set_tests_properties(SequenceVideoMaskTests PROPERTIES TIMEOUT 30
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    set_target_properties(ColorGradeFrameTests PROPERTIES AUTOMOC OFF)
    target_link_libraries(ColorGradeFrameTests PRIVATE Qt6::Gui)
    target_compile_options(ColorGradeFrameTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_test(NAME ColorGradeFrameTests COMMAND ColorGradeFrameTests)
    set_tests_properties(ColorGradeFrameTests PROPERTIES TIMEOUT 30
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(DisplayScopesTests tests/displayscopestests.cpp src/media/displayscopes.cpp src/media/colorgradeframe.cpp)
    set_target_properties(DisplayScopesTests PROPERTIES AUTOMOC OFF)
    target_link_libraries(DisplayScopesTests PRIVATE Qt6::Gui)
    target_compile_options(DisplayScopesTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_test(NAME DisplayScopesTests COMMAND DisplayScopesTests)
    set_tests_properties(DisplayScopesTests PROPERTIES TIMEOUT 30
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(SequenceTransitionWindowTests tests/sequencetransitionwindowtests.cpp)
    set_target_properties(SequenceTransitionWindowTests PROPERTIES AUTOMOC OFF)
    target_link_libraries(SequenceTransitionWindowTests PRIVATE sceneforge_core)
    target_compile_options(SequenceTransitionWindowTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_test(NAME SequenceTransitionWindowTests COMMAND SequenceTransitionWindowTests)
    set_tests_properties(SequenceTransitionWindowTests PROPERTIES TIMEOUT 30
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(TransitionFrameTests tests/transitionframetests.cpp src/media/transitionframe.cpp)
    set_target_properties(TransitionFrameTests PROPERTIES AUTOMOC OFF)
    target_link_libraries(TransitionFrameTests PRIVATE Qt6::Core Qt6::Gui)
    target_compile_options(TransitionFrameTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_test(NAME TransitionFrameTests COMMAND TransitionFrameTests)
    set_tests_properties(TransitionFrameTests PROPERTIES TIMEOUT 30
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(RetimedFrameTests tests/retimedframetests.cpp
        src/media/frametime.cpp src/media/retimedframe.cpp)
    set_target_properties(RetimedFrameTests PROPERTIES AUTOMOC OFF)
    target_compile_options(RetimedFrameTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_test(NAME RetimedFrameTests COMMAND RetimedFrameTests)
    set_tests_properties(RetimedFrameTests PROPERTIES TIMEOUT 30)
    qt_add_executable(SequenceVideoRetimeTests tests/sequencevideoretimetests.cpp)
    target_link_libraries(SequenceVideoRetimeTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME SequenceVideoRetimeTests COMMAND SequenceVideoRetimeTests)
    set_tests_properties(SequenceVideoRetimeTests PROPERTIES TIMEOUT 60
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(SequenceVideoRetimeStorageTests tests/sequencevideoretimestoragetests.cpp)
    target_link_libraries(SequenceVideoRetimeStorageTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME SequenceVideoRetimeStorageTests COMMAND SequenceVideoRetimeStorageTests)
    set_tests_properties(SequenceVideoRetimeStorageTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(SequenceVideoTransitionStorageTests tests/sequencevideotransitionstoragetests.cpp)
    target_link_libraries(SequenceVideoTransitionStorageTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME SequenceVideoTransitionStorageTests COMMAND SequenceVideoTransitionStorageTests)
    set_tests_properties(SequenceVideoTransitionStorageTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(SequenceHistoryTests tests/sequencehistorytests.cpp)
    qt_add_executable(SequenceFormatTests tests/sequenceformattests.cpp)
    qt_add_executable(SequenceTimingStorageTests tests/sequencetimingstoragetests.cpp)
    qt_add_executable(SequenceAnnotationTests tests/sequenceannotationtests.cpp)
    qt_add_executable(SequenceOriginsTests tests/sequenceoriginstests.cpp)
    qt_add_executable(SequenceGroupTests tests/sequencegrouptests.cpp)
    qt_add_executable(SequenceLockTests tests/sequencelocktests.cpp)
    qt_add_executable(SequenceMoveTests tests/sequencemovetests.cpp)
    qt_add_executable(SequenceSyncTests tests/sequencesynctests.cpp)
    qt_add_executable(SequenceVideoEffectStorageTests tests/sequencevideoeffectstoragetests.cpp)
    qt_add_executable(SequenceColorGradeStorageTests tests/sequencecolorgradestoragetests.cpp)
    target_link_libraries(SequenceColorGradeStorageTests PRIVATE sceneforge_core Qt6::Sql)
    add_test(NAME SequenceColorGradeStorageTests COMMAND SequenceColorGradeStorageTests)
    set_tests_properties(SequenceColorGradeStorageTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(SequenceColorGradeTests tests/sequencecolorgradetests.cpp)
    target_link_libraries(SequenceColorGradeTests PRIVATE sceneforge_core Qt6::Gui)
    add_test(NAME SequenceColorGradeTests COMMAND SequenceColorGradeTests)
    set_tests_properties(SequenceColorGradeTests PROPERTIES TIMEOUT 60
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(SequenceVideoMaskStorageTests tests/sequencevideomaskstoragetests.cpp)
    target_link_libraries(SequenceVideoMaskStorageTests PRIVATE sceneforge_core Qt6::Sql)
    add_test(NAME SequenceVideoMaskStorageTests COMMAND SequenceVideoMaskStorageTests)
    set_tests_properties(SequenceVideoMaskStorageTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(SequenceMaskEffectTests tests/sequencemaskeffecttests.cpp)
    target_link_libraries(SequenceMaskEffectTests PRIVATE sceneforge_core Qt6::Gui)
    add_test(NAME SequenceMaskEffectTests COMMAND SequenceMaskEffectTests)
    set_tests_properties(SequenceMaskEffectTests PROPERTIES TIMEOUT 60
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(MaskGeometryControllerTests tests/maskgeometrycontrollertests.cpp)
    target_link_libraries(MaskGeometryControllerTests PRIVATE sceneforge_core Qt6::Gui)
    add_test(NAME MaskGeometryControllerTests COMMAND MaskGeometryControllerTests)
    set_tests_properties(MaskGeometryControllerTests PROPERTIES TIMEOUT 30
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(SequenceEffectInputPlanTests tests/sequenceeffectinputplantests.cpp)
    target_link_libraries(SequenceEffectInputPlanTests PRIVATE sceneforge_core)
    add_test(NAME SequenceEffectInputPlanTests COMMAND SequenceEffectInputPlanTests)
    set_tests_properties(SequenceEffectInputPlanTests PROPERTIES TIMEOUT 30
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(ChromaKeyFrameTests tests/chromakeyframetests.cpp src/media/chromakeyframe.cpp)
    target_link_libraries(ChromaKeyFrameTests PRIVATE Qt6::Gui)
    add_test(NAME ChromaKeyFrameTests COMMAND ChromaKeyFrameTests)
    set_tests_properties(ChromaKeyFrameTests PROPERTIES TIMEOUT 30
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(FrameColorSampleTests tests/framecolorsampletests.cpp src/media/framecolorsample.cpp)
    target_link_libraries(FrameColorSampleTests PRIVATE Qt6::Gui)
    add_test(NAME FrameColorSampleTests COMMAND FrameColorSampleTests)
    set_tests_properties(FrameColorSampleTests PROPERTIES TIMEOUT 30
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(SequenceChromaKeyTests tests/sequencechromakeytests.cpp)
    add_executable(FrameFilterTests tests/framefiltertests.cpp src/media/blurframe.cpp src/media/sharpenframe.cpp src/media/grainframe.cpp src/media/styleframe.cpp)
    target_link_libraries(FrameFilterTests PRIVATE Qt6::Gui)
    add_test(NAME FrameFilterTests COMMAND FrameFilterTests)
    set_tests_properties(FrameFilterTests PROPERTIES TIMEOUT 60
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(SequenceFilterTests tests/sequencefiltertests.cpp)
    target_link_libraries(SequenceFilterTests PRIVATE sceneforge_core Qt6::Gui)
    add_test(NAME SequenceFilterTests COMMAND SequenceFilterTests)
    set_tests_properties(SequenceFilterTests PROPERTIES TIMEOUT 60
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(SequenceFilterStorageTests tests/sequencefilterstoragetests.cpp)
    target_link_libraries(SequenceFilterStorageTests PRIVATE sceneforge_core Qt6::Sql)
    add_test(NAME SequenceFilterStorageTests COMMAND SequenceFilterStorageTests)
    set_tests_properties(SequenceFilterStorageTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    target_link_libraries(SequenceChromaKeyTests PRIVATE sceneforge_core Qt6::Gui)
    add_test(NAME SequenceChromaKeyTests COMMAND SequenceChromaKeyTests)
    set_tests_properties(SequenceChromaKeyTests PROPERTIES TIMEOUT 60
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(SequenceChromaKeyStorageTests tests/sequencechromakeystoragetests.cpp)
    target_link_libraries(SequenceChromaKeyStorageTests PRIVATE sceneforge_core Qt6::Sql)
    add_test(NAME SequenceChromaKeyStorageTests COMMAND SequenceChromaKeyStorageTests)
    set_tests_properties(SequenceChromaKeyStorageTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(DisplayScopesControllerTests tests/displayscopescontrollertests.cpp)
    target_link_libraries(DisplayScopesControllerTests PRIVATE sceneforge_core Qt6::Gui)
    add_test(NAME DisplayScopesControllerTests COMMAND DisplayScopesControllerTests)
    set_tests_properties(DisplayScopesControllerTests PROPERTIES TIMEOUT 30
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    target_link_libraries(SequenceVideoEffectStorageTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME SequenceVideoEffectStorageTests COMMAND SequenceVideoEffectStorageTests)
    set_tests_properties(SequenceVideoEffectStorageTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(SequenceVideoEffectTests tests/sequencevideoeffecttests.cpp)
    target_link_libraries(SequenceVideoEffectTests PRIVATE sceneforge_core Qt6::Core Qt6::Gui)
    add_test(NAME SequenceVideoEffectTests COMMAND SequenceVideoEffectTests)
    set_tests_properties(SequenceVideoEffectTests PROPERTIES TIMEOUT 60
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(SequenceMulticamTests tests/sequencemulticamtests.cpp)
    qt_add_executable(SequenceMulticamStorageTests tests/sequencemulticamstoragetests.cpp)
    target_link_libraries(SequenceMulticamStorageTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME SequenceMulticamStorageTests COMMAND SequenceMulticamStorageTests)
    set_tests_properties(SequenceMulticamStorageTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    target_link_libraries(SequenceMulticamTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME SequenceMulticamTests COMMAND SequenceMulticamTests)
    set_tests_properties(SequenceMulticamTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(SequenceProductionTests tests/sequenceproductiontests.cpp)
    target_link_libraries(SequenceProductionTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME SequenceProductionTests COMMAND SequenceProductionTests)
    set_tests_properties(SequenceProductionTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    target_link_libraries(SequenceSyncTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME SequenceSyncTests COMMAND SequenceSyncTests)
    set_tests_properties(SequenceSyncTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(SequenceCutTests tests/sequencecuttests.cpp)
    qt_add_executable(SequenceFineEditTests tests/sequencefineedittests.cpp)
    target_link_libraries(SequenceFineEditTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME SequenceFineEditTests COMMAND SequenceFineEditTests)
    set_tests_properties(SequenceFineEditTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(SequenceAssemblyTests tests/sequenceassemblytests.cpp)
    target_link_libraries(SequenceAssemblyTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME SequenceAssemblyTests COMMAND SequenceAssemblyTests)
    set_tests_properties(SequenceAssemblyTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    target_link_libraries(SequenceCutTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME SequenceCutTests COMMAND SequenceCutTests)
    set_tests_properties(SequenceCutTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    target_link_libraries(SequenceMoveTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME SequenceMoveTests COMMAND SequenceMoveTests)
    set_tests_properties(SequenceMoveTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    target_link_libraries(SequenceLockTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME SequenceLockTests COMMAND SequenceLockTests)
    set_tests_properties(SequenceLockTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(SequenceCrossReuseTests tests/sequencecrossreusetests.cpp)
    target_link_libraries(SequenceCrossReuseTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME SequenceCrossReuseTests COMMAND SequenceCrossReuseTests)
    set_tests_properties(SequenceCrossReuseTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    target_link_libraries(SequenceGroupTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME SequenceGroupTests COMMAND SequenceGroupTests)
    set_tests_properties(SequenceGroupTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    target_link_libraries(SequenceOriginsTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME SequenceOriginsTests COMMAND SequenceOriginsTests)
    set_tests_properties(SequenceOriginsTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    target_link_libraries(SequenceAnnotationTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME SequenceAnnotationTests COMMAND SequenceAnnotationTests)
    set_tests_properties(SequenceAnnotationTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    target_link_libraries(SequenceTimingStorageTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME SequenceTimingStorageTests COMMAND SequenceTimingStorageTests)
    set_tests_properties(SequenceTimingStorageTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    target_link_libraries(SequenceFormatTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    qt_add_executable(TrustRightsTests tests/trustrightstests.cpp)
    qt_add_executable(TrustRiskTests tests/trustrisktests.cpp)
    qt_add_executable(TrustPackageTests tests/trustpackagetests.cpp)
    target_link_libraries(TrustPackageTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME TrustPackageTests COMMAND TrustPackageTests)
    set_tests_properties(TrustPackageTests PROPERTIES TIMEOUT 120 ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(ContentCredentialTests tests/contentcredentialtests.cpp)
    target_link_libraries(ContentCredentialTests PRIVATE sceneforge_core Qt6::Core Qt6::Gui)
    target_compile_definitions(ContentCredentialTests PRIVATE SCENEFORGE_CREDENTIAL_SAMPLE="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/c2pa/C.jpg")
    add_test(NAME ContentCredentialTests COMMAND ContentCredentialTests)
    set_tests_properties(ContentCredentialTests PROPERTIES TIMEOUT 90 SKIP_RETURN_CODE 77 ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    target_link_libraries(TrustRiskTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME TrustRiskTests COMMAND TrustRiskTests)
    set_tests_properties(TrustRiskTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(PrivacyRecordsTests tests/privacyrecordstests.cpp)
    target_link_libraries(PrivacyRecordsTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME PrivacyRecordsTests COMMAND PrivacyRecordsTests)
    set_tests_properties(PrivacyRecordsTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    target_link_libraries(TrustRightsTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME TrustRightsTests COMMAND TrustRightsTests)
    set_tests_properties(TrustRightsTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_test(NAME SequenceFormatTests COMMAND SequenceFormatTests)
    set_tests_properties(SequenceFormatTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    target_link_libraries(SequenceHistoryTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME SequenceHistoryTests COMMAND SequenceHistoryTests)
    set_tests_properties(SequenceHistoryTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(TimecodeTests tests/timecodetests.cpp)
    target_link_libraries(TimecodeTests PRIVATE sceneforge_core Qt6::Core)
    add_test(NAME TimecodeTests COMMAND TimecodeTests)
    set_tests_properties(TimecodeTests PROPERTIES TIMEOUT 30
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(SequenceGraphicsTests tests/sequencegraphicstests.cpp src/media/sequencegraphicrender.cpp)
    qt_add_executable(GraphicAnimationTests tests/graphicanimationtests.cpp)
    target_link_libraries(GraphicAnimationTests PRIVATE sceneforge_core Qt6::Core)
    add_test(NAME GraphicAnimationTests COMMAND GraphicAnimationTests)
    set_tests_properties(GraphicAnimationTests PROPERTIES TIMEOUT 30
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(StillImageTests tests/stillimagetests.cpp)
    target_link_libraries(StillImageTests PRIVATE sceneforge_core Qt6::Gui)
    add_test(NAME StillImageTests COMMAND StillImageTests)
    set_tests_properties(StillImageTests PROPERTIES TIMEOUT 90
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    target_link_libraries(SequenceGraphicsTests PRIVATE sceneforge_core Qt6::Gui Qt6::Sql)
    add_test(NAME SequenceGraphicsTests COMMAND SequenceGraphicsTests)
    set_tests_properties(SequenceGraphicsTests PROPERTIES TIMEOUT 120
        ENVIRONMENT "QT_QPA_PLATFORM=windows"
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(SequenceSubtitleTests tests/sequencesubtitletests.cpp)
    qt_add_executable(SequenceSubtitleStyleTests tests/sequencesubtitlestyletests.cpp)
    target_link_libraries(SequenceSubtitleStyleTests PRIVATE sceneforge_core Qt6::Gui)
    add_test(NAME SequenceSubtitleStyleTests COMMAND SequenceSubtitleStyleTests)
    set_tests_properties(SequenceSubtitleStyleTests PROPERTIES TIMEOUT 45 ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(SequenceSubtitleStyleWorkflowTests tests/sequencesubtitlestyleworkflowtests.cpp)
    target_link_libraries(SequenceSubtitleStyleWorkflowTests PRIVATE sceneforge_sequence_ui Qt6::Gui Qt6::Sql)
    if(TARGET SceneForgeMediaProbeWorker AND TARGET SceneForgePictureWorker)
        add_dependencies(SequenceSubtitleStyleWorkflowTests SceneForgeMediaProbeWorker SceneForgePictureWorker)
        add_test(NAME SequenceSubtitleStyleWorkflowTests COMMAND SequenceSubtitleStyleWorkflowTests
            $<TARGET_FILE:SceneForgeMediaProbeWorker> $<TARGET_FILE:SceneForgePictureWorker>)
        set_tests_properties(SequenceSubtitleStyleWorkflowTests PROPERTIES TIMEOUT 180 ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    else()
        message(STATUS "SequenceSubtitleStyleWorkflowTests cannot run without verified media probe and picture workers")
    endif()
    qt_add_executable(SequenceSubtitlePresentationTests tests/sequencesubtitlepresentationtests.cpp)
    target_link_libraries(SequenceSubtitlePresentationTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME SequenceSubtitlePresentationTests COMMAND SequenceSubtitlePresentationTests)
    set_tests_properties(SequenceSubtitlePresentationTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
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
    qt_add_executable(SubtitleCueExchangeTests tests/subtitlecueexchangetests.cpp)
    target_link_libraries(SubtitleCueExchangeTests PRIVATE sceneforge_core Qt6::Core)
    add_test(NAME SubtitleCueExchangeTests COMMAND SubtitleCueExchangeTests)
    set_tests_properties(SubtitleCueExchangeTests PROPERTIES TIMEOUT 30
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(SubtitleTrackExchangeTests tests/subtitletrackexchangetests.cpp)
    target_link_libraries(SubtitleTrackExchangeTests PRIVATE sceneforge_core Qt6::Core Qt6::Sql)
    add_test(NAME SubtitleTrackExchangeTests COMMAND SubtitleTrackExchangeTests)
    set_tests_properties(SubtitleTrackExchangeTests PROPERTIES TIMEOUT 60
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
    qt_add_executable(AudioEnvelopeTests tests/audioenvelopetests.cpp src/media/audioenvelope.cpp)
    target_compile_options(AudioEnvelopeTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_test(NAME AudioEnvelopeTests COMMAND AudioEnvelopeTests)
    qt_add_executable(SequenceAudioAutomationTests tests/sequenceaudioautomationtests.cpp)
    target_link_libraries(SequenceAudioAutomationTests PRIVATE sceneforge_core Qt6::Sql)
    target_compile_options(SequenceAudioAutomationTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_test(NAME SequenceAudioAutomationTests COMMAND SequenceAudioAutomationTests)
    qt_add_executable(SequenceAudioAutomationWorkflowTests tests/sequenceaudioautomationworkflowtests.cpp)
    target_link_libraries(SequenceAudioAutomationWorkflowTests PRIVATE sceneforge_core Qt6::Sql)
    target_compile_options(SequenceAudioAutomationWorkflowTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_test(NAME SequenceAudioAutomationWorkflowTests COMMAND SequenceAudioAutomationWorkflowTests)
    set_tests_properties(SequenceAudioAutomationWorkflowTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    set_tests_properties(SequenceAudioAutomationTests PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    qt_add_executable(PcmResamplerTests tests/pcmresamplertests.cpp)
    qt_add_executable(PcmFormatTests tests/pcmformattests.cpp)
    qt_add_executable(HighResolutionAudioTests tests/highresolutionaudiotests.cpp)
    qt_add_executable(SpeechGenerationTests tests/speechgenerationtests.cpp)
    qt_add_executable(SpeechBatchTests tests/speechbatchtests.cpp)
    qt_add_executable(VoiceSelectionTests tests/voiceselectiontests.cpp)
    qt_add_executable(SpeechPlanTests tests/speechplantests.cpp)
    qt_add_executable(AudioSignalCheckTests tests/audiosignalchecktests.cpp)
    qt_add_executable(PcmLoudnessTests tests/pcmloudnesstests.cpp
        src/media/pcmsignalanalysis.cpp src/media/waveaudio.cpp)
    target_link_libraries(PcmLoudnessTests PRIVATE Qt6::Core)
    target_compile_options(PcmLoudnessTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_test(NAME PcmLoudnessTests COMMAND PcmLoudnessTests)
    set_tests_properties(PcmLoudnessTests PROPERTIES TIMEOUT 60
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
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
    if(SCENEFORGE_FFMPEG_PREFIX)
        target_compile_definitions(ProjectUiTests PRIVATE
            SCENEFORGE_TEST_FFMPEG_EXECUTABLE="${SCENEFORGE_FFMPEG_PREFIX}/bin/ffmpeg.exe")
    endif()
    add_test(NAME ProjectUiTests COMMAND ProjectUiTests -o "${CMAKE_CURRENT_BINARY_DIR}/project-ui-results.txt,txt")
    add_dependencies(ProjectUiTests SceneForgeDocumentWorker SceneForgeExportWorker DocumentExportTests)
    if(TARGET SceneForgeSequenceExportWorker)
        add_dependencies(ProjectUiTests SceneForgeSequenceExportWorker)
    endif()
    if(TARGET SceneForgeMediaProbeWorker)
        add_dependencies(ProjectUiTests SceneForgeMediaProbeWorker)
    endif()
    if(TARGET SceneForgePictureWorker)
        add_dependencies(ProjectUiTests SceneForgePictureWorker SceneForgeSequenceWorker)
    endif()
    if(TARGET SceneForgeMotionWorker)
        add_dependencies(ProjectUiTests SceneForgeMotionWorker)
    endif()
    set_tests_properties(ProjectUiTests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
    )
endif()
include(cmake/ContentCredentials.cmake)
