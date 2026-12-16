# 真实解码独立于作品模型；未配置 SDK 时不产生虚假的媒体能力。
set(SCENEFORGE_FFMPEG_PREFIX "" CACHE PATH "FFmpeg 8.1 shared SDK for verified media probing")
add_library(sceneforge_probe_contract STATIC src/media/decodedprobereceipt.cpp src/media/decodedprobereader.cpp
    src/media/mediastreaminventorycodec.cpp src/media/sequencevideocolor.cpp src/media/videoproxyplan.cpp)
set_target_properties(sceneforge_probe_contract PROPERTIES AUTOMOC OFF)
target_link_libraries(sceneforge_probe_contract PUBLIC Qt6::Core)
add_library(sceneforge_proxy_store STATIC src/media/videoproxyrecord.cpp src/media/videoproxystore.cpp
    src/media/videoproxycatalog.cpp src/media/videoproxycleanup.cpp)
set_target_properties(sceneforge_proxy_store PROPERTIES AUTOMOC OFF)
target_link_libraries(sceneforge_proxy_store PUBLIC sceneforge_probe_contract)
add_library(sceneforge_sequence_probe STATIC src/platform/mediaworkerprocessguard.cpp src/media/mediaworkerclient.cpp src/media/decodedwavesnapshot.cpp
    src/media/decodedmediaprobeclient.cpp src/media/sequencemediaprobe.cpp
    src/media/mediaextractworker.cpp
    src/media/mediastreaminventoryclient.cpp
    src/media/videoproxyworker.cpp src/media/videoproxyworkflow.cpp src/media/videoproxyreport.cpp src/media/storedvideoproxysnapshot.cpp
    src/media/mediacompatibility.cpp src/media/mediacompatibilityreport.cpp src/media/mediasupportmatrix.cpp
    src/media/sequencemediasession.cpp src/media/sequenceaudioreader.cpp src/media/sequencedialogueanalysis.cpp
    src/media/sequencerendersnapshot.cpp src/media/sequencerendercodec.cpp
    src/media/sequencerenderrequest.cpp src/media/sequencemixsnapshot.cpp
    src/media/sequencepicture.cpp src/media/sequenceexportplan.cpp src/media/sequencepicturesnapshot.cpp src/media/sequencemulticamview.cpp
    src/media/sequencepicturecache.cpp src/media/sequencecacheidentity.cpp src/media/sequenceexportrequest.cpp
    src/media/sequenceexportprogress.cpp)
set_target_properties(sceneforge_sequence_probe PROPERTIES AUTOMOC OFF)
target_link_libraries(sceneforge_sequence_probe PUBLIC sceneforge_core sceneforge_probe_contract sceneforge_proxy_store)
add_library(sceneforge_sequence_ui STATIC src/media/sequencesourcecontroller.h src/media/sequencesourcecontroller.cpp
    src/media/mediacapabilitycontroller.h src/media/mediacapabilitycontroller.cpp
    src/media/videoproxycontroller.h src/media/videoproxycontroller.cpp src/media/videoproxycleanupcontroller.cpp
    src/media/sequencecompatibility.h src/media/sequencecompatibility.cpp
    src/media/sequenceformatinspector.h src/media/sequenceformatinspector.cpp
    src/media/sequenceformatsources.cpp src/media/sequencedeliverycomparison.cpp
    src/media/sequencepreviewplan.cpp src/media/sequenceframeanalysis.cpp src/media/sequencepreviewjob.cpp
    src/media/sequencepreviewcontroller.h src/media/sequencepreviewcontroller.cpp
    src/media/sequenceexportcontroller.h src/media/sequenceexportcontroller.cpp
    src/media/sequenceeffectreferencejob.cpp
    src/media/sequenceeffectreferencecontroller.h src/media/sequenceeffectreferencecontroller.cpp
    src/media/mediaextractioncontroller.h src/media/mediaextractioncontroller.cpp
    src/media/mediaprocessingcontroller.h src/media/mediaprocessingcontroller.cpp)
set_target_properties(sceneforge_sequence_ui PROPERTIES AUTOMOC ON)
target_link_libraries(sceneforge_sequence_ui PUBLIC sceneforge_sequence_probe)
target_link_libraries(SceneForge PRIVATE sceneforge_sequence_ui)
if(BUILD_TESTING)
    add_executable(SequenceExportPlanTests tests/sequenceexportplantests.cpp)
    set_target_properties(SequenceExportPlanTests PROPERTIES AUTOMOC OFF)
    target_link_libraries(SequenceExportPlanTests PRIVATE sceneforge_sequence_probe)
    target_compile_options(SequenceExportPlanTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_test(NAME SequenceExportPlanTests COMMAND SequenceExportPlanTests)
    set_tests_properties(SequenceExportPlanTests PROPERTIES TIMEOUT 30
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(SequencePictureCacheTests tests/sequencepicturecachetests.cpp)
    set_target_properties(SequencePictureCacheTests PROPERTIES AUTOMOC OFF)
    target_link_libraries(SequencePictureCacheTests PRIVATE sceneforge_sequence_probe)
    target_compile_options(SequencePictureCacheTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_test(NAME SequencePictureCacheTests COMMAND SequencePictureCacheTests)
    set_tests_properties(SequencePictureCacheTests PROPERTIES TIMEOUT 30
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
endif()
if(MINGW)
    target_compile_options(sceneforge_proxy_store PRIVATE -Wall -Wextra -Wpedantic -Werror)
    target_compile_options(sceneforge_probe_contract PRIVATE -Wall -Wextra -Wpedantic -Werror)
    target_compile_options(sceneforge_sequence_probe PRIVATE -Wall -Wextra -Wpedantic -Werror)
    target_compile_options(sceneforge_sequence_ui PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
if(NOT SCENEFORGE_FFMPEG_PREFIX)
    message(STATUS "Verified media probe unavailable: SCENEFORGE_FFMPEG_PREFIX is not configured")
    return()
endif()
if(NOT WIN32 OR NOT MINGW)
    message(FATAL_ERROR "The verified media probe currently requires the validated Windows MinGW SDK")
endif()
foreach(component avcodec avformat avutil swresample swscale)
    if(NOT EXISTS "${SCENEFORGE_FFMPEG_PREFIX}/lib/lib${component}.dll.a")
        message(FATAL_ERROR "Missing FFmpeg import library: ${component}")
    endif()
endforeach()
add_library(sceneforge_media_probe STATIC
    src/media/avproxywriter.cpp src/media/videoproxygenerator.cpp
    src/media/mediastreaminventory.cpp
    src/media/decodedmediaprobe.cpp src/media/decodedmediaprobe.h
    src/media/decodedframeextract.cpp src/media/decodedframeextract.h
    src/media/avprobeinput.cpp src/media/avprobeinput.h
    src/media/avproberuntime.cpp
    src/media/decodedwavecache.cpp src/media/decodedwavecache.h src/media/avdecodedframes.h
    src/media/avprobeframefacts.cpp src/media/avprobeframefacts.h)
set_target_properties(sceneforge_media_probe PROPERTIES AUTOMOC OFF)
target_include_directories(sceneforge_media_probe SYSTEM PRIVATE "${SCENEFORGE_FFMPEG_PREFIX}/include")
target_link_libraries(sceneforge_media_probe PUBLIC Qt6::Core sceneforge_probe_contract PRIVATE
    "${SCENEFORGE_FFMPEG_PREFIX}/lib/libavcodec.dll.a"
    "${SCENEFORGE_FFMPEG_PREFIX}/lib/libavformat.dll.a"
    "${SCENEFORGE_FFMPEG_PREFIX}/lib/libavutil.dll.a"
    "${SCENEFORGE_FFMPEG_PREFIX}/lib/libswresample.dll.a"
    "${SCENEFORGE_FFMPEG_PREFIX}/lib/libswscale.dll.a")
target_compile_options(sceneforge_media_probe PRIVATE -Wall -Wextra -Wpedantic -Werror)
add_executable(SceneForgeMediaProbeWorker src/workers/mediaprobemain.cpp src/workers/mediaprobebudget.cpp)
set_target_properties(SceneForgeMediaProbeWorker PROPERTIES AUTOMOC OFF)
set_target_properties(SceneForgeMediaProbeWorker PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/media-probe")
target_include_directories(SceneForgeMediaProbeWorker SYSTEM PRIVATE "${SCENEFORGE_FFMPEG_PREFIX}/include")
target_link_libraries(SceneForgeMediaProbeWorker PRIVATE sceneforge_media_probe)
target_compile_options(SceneForgeMediaProbeWorker PRIVATE -Wall -Wextra -Wpedantic -Werror)
get_filename_component(_probe_toolchain_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
set_property(TARGET SceneForgeMediaProbeWorker APPEND PROPERTY LINK_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/BundleNativeRuntime.cmake")
add_custom_command(TARGET SceneForgeMediaProbeWorker POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${SCENEFORGE_FFMPEG_PREFIX}/bin/avcodec-62.dll"
        "${SCENEFORGE_FFMPEG_PREFIX}/bin/avformat-62.dll"
        "${SCENEFORGE_FFMPEG_PREFIX}/bin/avutil-60.dll"
        "${SCENEFORGE_FFMPEG_PREFIX}/bin/swresample-6.dll"
        "${SCENEFORGE_FFMPEG_PREFIX}/bin/swscale-9.dll"
        "$<TARGET_FILE_DIR:SceneForgeMediaProbeWorker>"
    COMMAND ${CMAKE_COMMAND}
        "-DWORKER=$<TARGET_FILE:SceneForgeMediaProbeWorker>"
        "-DQT_BIN=$<TARGET_FILE_DIR:Qt6::Core>" "-DTOOLCHAIN_BIN=${_probe_toolchain_bin}"
        "-DFFMPEG_BIN=${SCENEFORGE_FFMPEG_PREFIX}/bin" "-DOBJDUMP=${CMAKE_OBJDUMP}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/BundleNativeRuntime.cmake")
add_dependencies(SceneForge SceneForgeMediaProbeWorker)
add_custom_command(TARGET SceneForge POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${SCENEFORGE_FFMPEG_PREFIX}/bin" "$<TARGET_FILE_DIR:SceneForge>/media-processing"
    COMMENT "Bundling the fixed FFmpeg command line tools for independent media processing")
if(BUILD_TESTING)
    add_executable(StoredVideoProxySnapshotTests tests/storedvideoproxysnapshottests.cpp)
    set_target_properties(StoredVideoProxySnapshotTests PROPERTIES AUTOMOC OFF)
    target_link_libraries(StoredVideoProxySnapshotTests PRIVATE sceneforge_sequence_probe)
    target_compile_options(StoredVideoProxySnapshotTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_dependencies(StoredVideoProxySnapshotTests SceneForgeMediaProbeWorker)
    add_test(NAME StoredVideoProxySnapshotTests COMMAND StoredVideoProxySnapshotTests "$<TARGET_FILE:SceneForgeMediaProbeWorker>" "${SCENEFORGE_FFMPEG_PREFIX}/bin/ffmpeg.exe")
    set_tests_properties(StoredVideoProxySnapshotTests PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(VideoProxyWorkflowTests tests/videoproxyworkflowtests.cpp)
    set_target_properties(VideoProxyWorkflowTests PROPERTIES AUTOMOC OFF)
    target_link_libraries(VideoProxyWorkflowTests PRIVATE sceneforge_sequence_ui)
    target_compile_options(VideoProxyWorkflowTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_dependencies(VideoProxyWorkflowTests SceneForgeMediaProbeWorker)
    add_test(NAME VideoProxyWorkflowTests COMMAND VideoProxyWorkflowTests "$<TARGET_FILE:SceneForgeMediaProbeWorker>" "${SCENEFORGE_FFMPEG_PREFIX}/bin/ffmpeg.exe")
    set_tests_properties(VideoProxyWorkflowTests PROPERTIES TIMEOUT 240 RUN_SERIAL TRUE
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(VideoProxyStoreTests tests/videoproxystoretests.cpp)
    set_target_properties(VideoProxyStoreTests PROPERTIES AUTOMOC OFF)
    target_link_libraries(VideoProxyStoreTests PRIVATE sceneforge_media_probe sceneforge_proxy_store)
    target_compile_options(VideoProxyStoreTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_test(NAME VideoProxyStoreTests COMMAND VideoProxyStoreTests "${SCENEFORGE_FFMPEG_PREFIX}/bin/ffmpeg.exe")
    set_tests_properties(VideoProxyStoreTests PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${SCENEFORGE_FFMPEG_PREFIX}/bin;PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(VideoProxyTests tests/videoproxytests.cpp)
    set_target_properties(VideoProxyTests PROPERTIES AUTOMOC OFF)
    target_link_libraries(VideoProxyTests PRIVATE sceneforge_media_probe)
    target_compile_options(VideoProxyTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_dependencies(VideoProxyTests SceneForgeMediaProbeWorker)
    add_test(NAME VideoProxyTests COMMAND VideoProxyTests "${SCENEFORGE_FFMPEG_PREFIX}/bin/ffmpeg.exe"
        "$<TARGET_FILE:SceneForgeMediaProbeWorker>")
    set_tests_properties(VideoProxyTests PROPERTIES TIMEOUT 240 RUN_SERIAL TRUE
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${SCENEFORGE_FFMPEG_PREFIX}/bin;PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(SequenceEditorTests tests/sequenceeditortests.cpp)
    add_executable(SequenceFormatInspectorTests tests/sequenceformatinspectortests.cpp)
    set_target_properties(SequenceFormatInspectorTests PROPERTIES AUTOMOC OFF)
    target_link_libraries(SequenceFormatInspectorTests PRIVATE sceneforge_sequence_ui)
    target_compile_options(SequenceFormatInspectorTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_dependencies(SequenceFormatInspectorTests SceneForgeMediaProbeWorker)
    add_test(NAME SequenceFormatInspectorTests COMMAND SequenceFormatInspectorTests
        "$<TARGET_FILE:SceneForgeMediaProbeWorker>" "${SCENEFORGE_FFMPEG_PREFIX}/bin/ffmpeg.exe")
    set_tests_properties(SequenceFormatInspectorTests PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    set_target_properties(SequenceEditorTests PROPERTIES AUTOMOC OFF)
    target_link_libraries(SequenceEditorTests PRIVATE sceneforge_sequence_ui)
    target_compile_options(SequenceEditorTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_dependencies(SequenceEditorTests SceneForgeMediaProbeWorker)
    add_test(NAME SequenceEditorTests COMMAND SequenceEditorTests
        "$<TARGET_FILE:SceneForgeMediaProbeWorker>" "${SCENEFORGE_FFMPEG_PREFIX}/bin/ffmpeg.exe")
    set_tests_properties(SequenceEditorTests PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(MediaProbeBudgetTests tests/mediaprobebudgettests.cpp src/workers/mediaprobebudget.cpp)
    set_target_properties(MediaProbeBudgetTests PROPERTIES AUTOMOC OFF)
    target_link_libraries(MediaProbeBudgetTests PRIVATE Qt6::Core)
    target_compile_options(MediaProbeBudgetTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_test(NAME MediaProbeBudgetTests COMMAND MediaProbeBudgetTests)
    set_tests_properties(MediaProbeBudgetTests PROPERTIES TIMEOUT 20 RUN_SERIAL TRUE
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(DecodedMediaProbeTests tests/decodedmediaprobetests.cpp)
    set_target_properties(DecodedMediaProbeTests PROPERTIES AUTOMOC OFF)
    target_link_libraries(DecodedMediaProbeTests PRIVATE sceneforge_media_probe)
    add_dependencies(DecodedMediaProbeTests SceneForgeMediaProbeWorker)
    target_compile_options(DecodedMediaProbeTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_test(NAME DecodedMediaProbeTests COMMAND DecodedMediaProbeTests
        "${SCENEFORGE_FFMPEG_PREFIX}/bin/ffmpeg.exe" "$<TARGET_FILE:SceneForgeMediaProbeWorker>")
    set_tests_properties(DecodedMediaProbeTests PROPERTIES TIMEOUT 240 RUN_SERIAL TRUE
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${SCENEFORGE_FFMPEG_PREFIX}/bin;PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(SequenceMediaProbeTests tests/sequencemediaprobetests.cpp)
    set_target_properties(SequenceMediaProbeTests PROPERTIES AUTOMOC OFF)
    target_link_libraries(SequenceMediaProbeTests PRIVATE sceneforge_sequence_probe)
    target_compile_options(SequenceMediaProbeTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_dependencies(SequenceMediaProbeTests SceneForgeMediaProbeWorker)
    add_test(NAME SequenceMediaProbeTests COMMAND SequenceMediaProbeTests
        "${SCENEFORGE_FFMPEG_PREFIX}/bin/ffmpeg.exe" "$<TARGET_FILE:SceneForgeMediaProbeWorker>")
    set_tests_properties(SequenceMediaProbeTests PROPERTIES TIMEOUT 240 RUN_SERIAL TRUE
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(MediaExtractionTests tests/mediaextractiontests.cpp)
    set_target_properties(MediaExtractionTests PROPERTIES AUTOMOC OFF)
    target_link_libraries(MediaExtractionTests PRIVATE sceneforge_sequence_probe)
    target_compile_options(MediaExtractionTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_dependencies(MediaExtractionTests SceneForgeMediaProbeWorker)
    add_test(NAME MediaExtractionTests COMMAND MediaExtractionTests
        "${SCENEFORGE_FFMPEG_PREFIX}/bin/ffmpeg.exe" "$<TARGET_FILE:SceneForgeMediaProbeWorker>")
    set_tests_properties(MediaExtractionTests PROPERTIES TIMEOUT 240 RUN_SERIAL TRUE
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${SCENEFORGE_FFMPEG_PREFIX}/bin;PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(MediaProcessingTests tests/mediaprocessingtests.cpp)
    set_target_properties(MediaProcessingTests PROPERTIES AUTOMOC OFF)
    target_link_libraries(MediaProcessingTests PRIVATE sceneforge_sequence_ui)
    target_compile_options(MediaProcessingTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_test(NAME MediaProcessingTests COMMAND MediaProcessingTests "${SCENEFORGE_FFMPEG_PREFIX}/bin/ffmpeg.exe")
    set_tests_properties(MediaProcessingTests PROPERTIES TIMEOUT 300 RUN_SERIAL TRUE
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${SCENEFORGE_FFMPEG_PREFIX}/bin;PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
endif()
