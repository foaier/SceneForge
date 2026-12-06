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
    target_link_libraries(sceneforge_core PUBLIC Advapi32)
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
        tests/projectuitests.cpp
        tests/projectremovaltestbackend.h
        tests/nativefiledialogdriver.h
        tests/nativeaccessibilityprobe.h
    )
    target_link_libraries(ProjectUiTests
        PRIVATE
            sceneforge_core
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
    set_tests_properties(ProjectUiTests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
    )
endif()
