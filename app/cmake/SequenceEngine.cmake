# MLT 仅进入独立媒体适配库，主程序不直接加载它；当前接入已评估的固定源码与构建。
set(SCENEFORGE_MLT_SOURCE "" CACHE PATH "Validated MLT 7.42.0 source directory")
set(SCENEFORGE_MLT_BUILD "" CACHE PATH "Validated MLT 7.42.0 build directory")
if(NOT SCENEFORGE_MLT_SOURCE AND NOT SCENEFORGE_MLT_BUILD)
    return()
endif()
if(NOT WIN32 OR NOT MINGW OR NOT SCENEFORGE_FFMPEG_PREFIX)
    message(FATAL_ERROR "The sequence engine currently requires Windows MinGW and verified FFmpeg media preparation")
endif()
foreach(module mlt mlt++)
    if(NOT EXISTS "${SCENEFORGE_MLT_BUILD}/out/lib/lib${module}-7.dll.a")
        message(FATAL_ERROR "Missing validated MLT import library: ${module}")
    endif()
    add_library(sceneforge_${module} SHARED IMPORTED)
    set_target_properties(sceneforge_${module} PROPERTIES
        IMPORTED_IMPLIB "${SCENEFORGE_MLT_BUILD}/out/lib/lib${module}-7.dll.a"
        IMPORTED_LOCATION "${SCENEFORGE_MLT_BUILD}/out/lib${module}-7.dll")
endforeach()
add_library(sceneforge_sequence_engine STATIC src/media/sequencemltaudiograph.cpp src/media/sequencemixfile.cpp src/media/sequencemixrender.cpp)
set_target_properties(sceneforge_sequence_engine PROPERTIES AUTOMOC OFF)
target_include_directories(sceneforge_sequence_engine SYSTEM PRIVATE
    "${SCENEFORGE_MLT_SOURCE}/src" "${SCENEFORGE_MLT_SOURCE}/src/mlt++" "${SCENEFORGE_MLT_BUILD}/src/framework")
target_link_libraries(sceneforge_sequence_engine PUBLIC sceneforge_sequence_probe PRIVATE sceneforge_mlt sceneforge_mlt++)
target_compile_options(sceneforge_sequence_engine PRIVATE -Wall -Wextra -Wpedantic -Werror)
add_library(sceneforge_sequence_video STATIC src/media/sequencemltvideograph.cpp src/media/sequencemltvideosource.cpp
    src/media/sequencedisplaytransform.cpp src/media/sequencepicturerender.cpp src/media/sequencegraphicrender.cpp src/media/sequencemulticamrender.cpp
    src/media/sequencelayeredrender.cpp src/media/sequencetransitionrender.cpp src/media/transitionframe.cpp)
set_target_properties(sceneforge_sequence_video PROPERTIES AUTOMOC OFF)
target_include_directories(sceneforge_sequence_video SYSTEM PRIVATE
    "${SCENEFORGE_MLT_SOURCE}/src" "${SCENEFORGE_MLT_SOURCE}/src/mlt++" "${SCENEFORGE_MLT_BUILD}/src/framework"
    "${SCENEFORGE_FFMPEG_PREFIX}/include")
target_link_libraries(sceneforge_sequence_video PUBLIC sceneforge_sequence_probe PRIVATE sceneforge_mlt sceneforge_mlt++
    "${SCENEFORGE_FFMPEG_PREFIX}/lib/libavfilter.dll.a" "${SCENEFORGE_FFMPEG_PREFIX}/lib/libavutil.dll.a")
target_compile_options(sceneforge_sequence_video PRIVATE -Wall -Wextra -Wpedantic -Werror)
add_executable(SceneForgeSequenceWorker src/workers/sequencerendermain.cpp src/workers/mediaprobebudget.cpp)
set_target_properties(SceneForgeSequenceWorker PROPERTIES AUTOMOC OFF
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/sequence-engine")
set_property(TARGET SceneForgeSequenceWorker APPEND PROPERTY LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/cmake/BundleSequenceWorker.cmake")
target_include_directories(SceneForgeSequenceWorker SYSTEM PRIVATE
    "${SCENEFORGE_MLT_SOURCE}/src" "${SCENEFORGE_MLT_SOURCE}/src/mlt++" "${SCENEFORGE_MLT_BUILD}/src/framework")
target_link_libraries(SceneForgeSequenceWorker PRIVATE sceneforge_sequence_engine sceneforge_mlt sceneforge_mlt++)
target_compile_options(SceneForgeSequenceWorker PRIVATE -Wall -Wextra -Wpedantic -Werror)
get_filename_component(sequence_toolchain_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
add_custom_command(TARGET SceneForgeSequenceWorker POST_BUILD
    COMMAND ${CMAKE_COMMAND} "-DWORKER=$<TARGET_FILE:SceneForgeSequenceWorker>"
        "-DMLT_BUILD=${SCENEFORGE_MLT_BUILD}" "-DQT_BIN=$<TARGET_FILE_DIR:Qt6::Core>"
        "-DTOOLCHAIN_BIN=${sequence_toolchain_bin}" "-DOBJDUMP=${CMAKE_OBJDUMP}"
        "-DWITH_AVFILTER=ON" "-DFFMPEG_BIN=${SCENEFORGE_FFMPEG_PREFIX}/bin"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/BundleSequenceWorker.cmake" VERBATIM)
add_dependencies(SceneForge SceneForgeSequenceWorker)
add_executable(SceneForgePictureWorker src/workers/sequencepicturemain.cpp src/workers/mediaprobebudget.cpp)
set_target_properties(SceneForgePictureWorker PROPERTIES AUTOMOC OFF
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/sequence-video")
set_property(TARGET SceneForgePictureWorker APPEND PROPERTY LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/cmake/BundleSequenceWorker.cmake")
target_include_directories(SceneForgePictureWorker SYSTEM PRIVATE
    "${SCENEFORGE_MLT_SOURCE}/src" "${SCENEFORGE_MLT_SOURCE}/src/mlt++" "${SCENEFORGE_MLT_BUILD}/src/framework")
target_link_libraries(SceneForgePictureWorker PRIVATE sceneforge_sequence_video sceneforge_mlt sceneforge_mlt++)
target_compile_options(SceneForgePictureWorker PRIVATE -Wall -Wextra -Wpedantic -Werror)
add_custom_command(TARGET SceneForgePictureWorker POST_BUILD
    COMMAND ${CMAKE_COMMAND} "-DWORKER=$<TARGET_FILE:SceneForgePictureWorker>"
        "-DMLT_BUILD=${SCENEFORGE_MLT_BUILD}" "-DQT_BIN=$<TARGET_FILE_DIR:Qt6::Core>"
        "-DTOOLCHAIN_BIN=${sequence_toolchain_bin}" "-DOBJDUMP=${CMAKE_OBJDUMP}"
        "-DWITH_VIDEO=ON" "-DFFMPEG_BIN=${SCENEFORGE_FFMPEG_PREFIX}/bin"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/BundleSequenceWorker.cmake" VERBATIM)
add_dependencies(SceneForge SceneForgePictureWorker)
add_library(sceneforge_sequence_export STATIC src/media/sequenceexportrender.cpp)
set_target_properties(sceneforge_sequence_export PROPERTIES AUTOMOC OFF)
target_include_directories(sceneforge_sequence_export SYSTEM PRIVATE
    "${SCENEFORGE_MLT_SOURCE}/src" "${SCENEFORGE_MLT_SOURCE}/src/mlt++" "${SCENEFORGE_MLT_BUILD}/src/framework"
    "${SCENEFORGE_FFMPEG_PREFIX}/include")
target_link_libraries(sceneforge_sequence_export PUBLIC sceneforge_sequence_probe PRIVATE sceneforge_sequence_video
    sceneforge_sequence_engine sceneforge_mlt sceneforge_mlt++
    "${SCENEFORGE_FFMPEG_PREFIX}/lib/libavcodec.dll.a"
    "${SCENEFORGE_FFMPEG_PREFIX}/lib/libavformat.dll.a"
    "${SCENEFORGE_FFMPEG_PREFIX}/lib/libavutil.dll.a"
    "${SCENEFORGE_FFMPEG_PREFIX}/lib/libswresample.dll.a"
    "${SCENEFORGE_FFMPEG_PREFIX}/lib/libswscale.dll.a")
target_compile_options(sceneforge_sequence_export PRIVATE -Wall -Wextra -Wpedantic -Werror)
add_executable(SceneForgeSequenceExportWorker src/workers/sequenceexportmain.cpp src/workers/mediaprobebudget.cpp)
set_target_properties(SceneForgeSequenceExportWorker PROPERTIES AUTOMOC OFF
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/sequence-export")
set_property(TARGET SceneForgeSequenceExportWorker APPEND PROPERTY LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/cmake/BundleSequenceWorker.cmake")
target_include_directories(SceneForgeSequenceExportWorker SYSTEM PRIVATE
    "${SCENEFORGE_MLT_SOURCE}/src" "${SCENEFORGE_MLT_SOURCE}/src/mlt++" "${SCENEFORGE_MLT_BUILD}/src/framework"
    "${SCENEFORGE_FFMPEG_PREFIX}/include")
target_link_libraries(SceneForgeSequenceExportWorker PRIVATE sceneforge_sequence_export Qt6::Gui sceneforge_mlt sceneforge_mlt++)
target_compile_options(SceneForgeSequenceExportWorker PRIVATE -Wall -Wextra -Wpedantic -Werror)
add_custom_command(TARGET SceneForgeSequenceExportWorker POST_BUILD
    COMMAND ${CMAKE_COMMAND} "-DWORKER=$<TARGET_FILE:SceneForgeSequenceExportWorker>"
        "-DMLT_BUILD=${SCENEFORGE_MLT_BUILD}" "-DQT_BIN=$<TARGET_FILE_DIR:Qt6::Core>"
        "-DTOOLCHAIN_BIN=${sequence_toolchain_bin}" "-DOBJDUMP=${CMAKE_OBJDUMP}"
        "-DWITH_VIDEO=ON" "-DFFMPEG_BIN=${SCENEFORGE_FFMPEG_PREFIX}/bin"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/BundleSequenceWorker.cmake" VERBATIM)
add_dependencies(SceneForge SceneForgeSequenceExportWorker)
if(BUILD_TESTING)
    add_executable(SequenceTransitionRenderTests tests/sequencetransitionrendertests.cpp)
    set_target_properties(SequenceTransitionRenderTests PROPERTIES AUTOMOC OFF)
    target_include_directories(SequenceTransitionRenderTests SYSTEM PRIVATE
        "${SCENEFORGE_MLT_SOURCE}/src" "${SCENEFORGE_MLT_SOURCE}/src/mlt++" "${SCENEFORGE_MLT_BUILD}/src/framework")
    target_link_libraries(SequenceTransitionRenderTests PRIVATE sceneforge_sequence_video sceneforge_mlt sceneforge_mlt++)
    target_compile_options(SequenceTransitionRenderTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_dependencies(SequenceTransitionRenderTests SceneForgeMediaProbeWorker SceneForgePictureWorker)
    add_test(NAME SequenceTransitionRenderTests COMMAND SequenceTransitionRenderTests "$<TARGET_FILE:SceneForgeMediaProbeWorker>"
        "${SCENEFORGE_FFMPEG_PREFIX}/bin/ffmpeg.exe" "$<TARGET_FILE:SceneForgePictureWorker>")
    set_tests_properties(SequenceTransitionRenderTests PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
        ENVIRONMENT "MLT_REPOSITORY=${SCENEFORGE_MLT_BUILD}/out/lib/mlt;MLT_DATA=${SCENEFORGE_MLT_BUILD}/out/share/mlt;MLT_PROFILES_PATH=${SCENEFORGE_MLT_BUILD}/out/share/mlt/profiles"
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${SCENEFORGE_MLT_BUILD}/out;PATH=path_list_prepend:${SCENEFORGE_FFMPEG_PREFIX}/bin;PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(SequenceMulticamRenderTests tests/sequencemulticamrendertests.cpp)
    set_target_properties(SequenceMulticamRenderTests PROPERTIES AUTOMOC OFF)
    target_link_libraries(SequenceMulticamRenderTests PRIVATE sceneforge_sequence_ui)
    target_compile_options(SequenceMulticamRenderTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_dependencies(SequenceMulticamRenderTests SceneForgeMediaProbeWorker SceneForgePictureWorker SceneForgeSequenceWorker)
    add_test(NAME SequenceMulticamRenderTests COMMAND SequenceMulticamRenderTests "$<TARGET_FILE:SceneForgeMediaProbeWorker>"
        "$<TARGET_FILE:SceneForgePictureWorker>" "$<TARGET_FILE:SceneForgeSequenceWorker>" "${SCENEFORGE_FFMPEG_PREFIX}/bin/ffmpeg.exe")
    set_tests_properties(SequenceMulticamRenderTests PROPERTIES TIMEOUT 300 RUN_SERIAL TRUE
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_test(NAME SequenceMulticamUhdRenderSmokeTests COMMAND SequenceMulticamRenderTests
        "$<TARGET_FILE:SceneForgeMediaProbeWorker>" "$<TARGET_FILE:SceneForgePictureWorker>"
        "$<TARGET_FILE:SceneForgeSequenceWorker>" "${SCENEFORGE_FFMPEG_PREFIX}/bin/ffmpeg.exe" --uhd-only)
    set_tests_properties(SequenceMulticamUhdRenderSmokeTests PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(MediaCompatibilityTests tests/mediacompatibilitytests.cpp)
    set_target_properties(MediaCompatibilityTests PROPERTIES AUTOMOC OFF)
    target_link_libraries(MediaCompatibilityTests PRIVATE sceneforge_sequence_ui)
    target_compile_options(MediaCompatibilityTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_dependencies(MediaCompatibilityTests SceneForgeMediaProbeWorker SceneForgeSequenceWorker SceneForgePictureWorker)
    add_test(NAME MediaCompatibilityTests COMMAND MediaCompatibilityTests "$<TARGET_FILE:SceneForgeMediaProbeWorker>"
        "${SCENEFORGE_FFMPEG_PREFIX}/bin/ffmpeg.exe" "$<TARGET_FILE:SceneForgeSequenceWorker>" "$<TARGET_FILE:SceneForgePictureWorker>")
    set_tests_properties(MediaCompatibilityTests PROPERTIES TIMEOUT 300 RUN_SERIAL TRUE
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${SCENEFORGE_FFMPEG_PREFIX}/bin;PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(SequenceImageTests tests/sequenceimagetests.cpp)
    set_target_properties(SequenceImageTests PROPERTIES AUTOMOC OFF)
    target_link_libraries(SequenceImageTests PRIVATE sceneforge_sequence_ui Qt6::Gui Qt6::Sql)
    target_compile_options(SequenceImageTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_dependencies(SequenceImageTests SceneForgeMediaProbeWorker SceneForgePictureWorker)
    add_test(NAME SequenceImageTests COMMAND SequenceImageTests "$<TARGET_FILE:SceneForgeMediaProbeWorker>" "$<TARGET_FILE:SceneForgePictureWorker>")
    set_tests_properties(SequenceImageTests PROPERTIES TIMEOUT 180
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(SequencePreviewTests tests/sequencepreviewtests.cpp)
    add_executable(SequenceEffectReferenceTests tests/sequenceeffectreferencetests.cpp)
    set_target_properties(SequenceEffectReferenceTests PROPERTIES AUTOMOC OFF)
    target_link_libraries(SequenceEffectReferenceTests PRIVATE sceneforge_sequence_ui)
    target_compile_options(SequenceEffectReferenceTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_dependencies(SequenceEffectReferenceTests SceneForgeMediaProbeWorker SceneForgePictureWorker)
    add_test(NAME SequenceEffectReferenceTests COMMAND SequenceEffectReferenceTests "$<TARGET_FILE:SceneForgeMediaProbeWorker>"
        "$<TARGET_FILE:SceneForgePictureWorker>" "${SCENEFORGE_FFMPEG_PREFIX}/bin/ffmpeg.exe")
    set_tests_properties(SequenceEffectReferenceTests PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(SequenceProxyTests tests/sequenceproxytests.cpp)
    set_target_properties(SequenceProxyTests PROPERTIES AUTOMOC OFF)
    target_link_libraries(SequenceProxyTests PRIVATE sceneforge_sequence_probe)
    target_compile_options(SequenceProxyTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_dependencies(SequenceProxyTests SceneForgeMediaProbeWorker SceneForgePictureWorker SceneForgeSequenceWorker)
    add_test(NAME SequenceProxyTests COMMAND SequenceProxyTests "$<TARGET_FILE:SceneForgeMediaProbeWorker>"
        "$<TARGET_FILE:SceneForgePictureWorker>" "$<TARGET_FILE:SceneForgeSequenceWorker>" "${SCENEFORGE_FFMPEG_PREFIX}/bin/ffmpeg.exe")
    set_tests_properties(SequenceProxyTests PROPERTIES TIMEOUT 240 RUN_SERIAL TRUE
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    set_target_properties(SequencePreviewTests PROPERTIES AUTOMOC OFF)
    target_link_libraries(SequencePreviewTests PRIVATE sceneforge_sequence_ui)
    target_compile_options(SequencePreviewTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_dependencies(SequencePreviewTests SceneForgeMediaProbeWorker SceneForgeSequenceWorker SceneForgePictureWorker)
    add_test(NAME SequencePreviewTests COMMAND SequencePreviewTests "$<TARGET_FILE:SceneForgeMediaProbeWorker>"
        "$<TARGET_FILE:SceneForgeSequenceWorker>" "$<TARGET_FILE:SceneForgePictureWorker>" "${SCENEFORGE_FFMPEG_PREFIX}/bin/ffmpeg.exe")
    set_tests_properties(SequencePreviewTests PROPERTIES TIMEOUT 240 RUN_SERIAL TRUE
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(SequenceEngineVideoTests tests/sequenceenginevideotests.cpp)
    set_target_properties(SequenceEngineVideoTests PROPERTIES AUTOMOC OFF)
    target_include_directories(SequenceEngineVideoTests SYSTEM PRIVATE
        "${SCENEFORGE_MLT_SOURCE}/src" "${SCENEFORGE_MLT_SOURCE}/src/mlt++" "${SCENEFORGE_MLT_BUILD}/src/framework")
    target_link_libraries(SequenceEngineVideoTests PRIVATE sceneforge_sequence_video sceneforge_sequence_engine sceneforge_mlt sceneforge_mlt++)
    target_compile_options(SequenceEngineVideoTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_dependencies(SequenceEngineVideoTests SceneForgeMediaProbeWorker SceneForgePictureWorker SequenceRenderFaultWorker)
    add_test(NAME SequenceEngineVideoTests COMMAND SequenceEngineVideoTests "$<TARGET_FILE:SceneForgeMediaProbeWorker>"
        "${SCENEFORGE_FFMPEG_PREFIX}/bin/ffmpeg.exe" "$<TARGET_FILE:SceneForgePictureWorker>" "$<TARGET_FILE:SequenceRenderFaultWorker>")
    set_tests_properties(SequenceEngineVideoTests PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
        ENVIRONMENT "MLT_REPOSITORY=${SCENEFORGE_MLT_BUILD}/out/lib/mlt;MLT_DATA=${SCENEFORGE_MLT_BUILD}/out/share/mlt;MLT_PROFILES_PATH=${SCENEFORGE_MLT_BUILD}/out/share/mlt/profiles"
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${SCENEFORGE_MLT_BUILD}/out;PATH=path_list_prepend:${SCENEFORGE_FFMPEG_PREFIX}/bin;PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(SequenceRenderFaultWorker tests/sequencerenderfaultworker.cpp)
    set_target_properties(SequenceRenderFaultWorker PROPERTIES AUTOMOC OFF)
    target_link_libraries(SequenceRenderFaultWorker PRIVATE Qt6::Core)
    target_compile_options(SequenceRenderFaultWorker PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_executable(SequenceRenderWorkerTests tests/sequencerenderworkertests.cpp)
    set_target_properties(SequenceRenderWorkerTests PROPERTIES AUTOMOC OFF)
    target_link_libraries(SequenceRenderWorkerTests PRIVATE sceneforge_sequence_probe)
    target_compile_options(SequenceRenderWorkerTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_dependencies(SequenceRenderWorkerTests SceneForgeMediaProbeWorker SceneForgeSequenceWorker SequenceRenderFaultWorker)
    add_test(NAME SequenceRenderWorkerTests COMMAND SequenceRenderWorkerTests "$<TARGET_FILE:SceneForgeMediaProbeWorker>"
        "$<TARGET_FILE:SceneForgeSequenceWorker>" "$<TARGET_FILE:SequenceRenderFaultWorker>")
    set_tests_properties(SequenceRenderWorkerTests PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(SequenceEngineAudioTests tests/sequenceengineaudiotests.cpp)
    set_target_properties(SequenceEngineAudioTests PROPERTIES AUTOMOC OFF)
    target_include_directories(SequenceEngineAudioTests SYSTEM PRIVATE
        "${SCENEFORGE_MLT_SOURCE}/src" "${SCENEFORGE_MLT_SOURCE}/src/mlt++" "${SCENEFORGE_MLT_BUILD}/src/framework")
    target_link_libraries(SequenceEngineAudioTests PRIVATE sceneforge_sequence_engine sceneforge_mlt sceneforge_mlt++)
    target_compile_options(SequenceEngineAudioTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_dependencies(SequenceEngineAudioTests SceneForgeMediaProbeWorker)
    add_test(NAME SequenceEngineAudioTests COMMAND SequenceEngineAudioTests "$<TARGET_FILE:SceneForgeMediaProbeWorker>"
        "${SCENEFORGE_FFMPEG_PREFIX}/bin/ffmpeg.exe")
    set_tests_properties(SequenceEngineAudioTests PROPERTIES TIMEOUT 300 RUN_SERIAL TRUE
        ENVIRONMENT "MLT_REPOSITORY=${SCENEFORGE_MLT_BUILD}/out/lib/mlt;MLT_DATA=${SCENEFORGE_MLT_BUILD}/out/share/mlt;MLT_PROFILES_PATH=${SCENEFORGE_MLT_BUILD}/out/share/mlt/profiles"
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${SCENEFORGE_MLT_BUILD}/out;PATH=path_list_prepend:${SCENEFORGE_FFMPEG_PREFIX}/bin;PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
endif()
