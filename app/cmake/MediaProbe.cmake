# 真实解码独立于作品模型；未配置 SDK 时不产生虚假的媒体能力。
set(SCENEFORGE_FFMPEG_PREFIX "" CACHE PATH "FFmpeg 8.1 shared SDK for verified media probing")
add_library(sceneforge_probe_contract STATIC src/media/decodedprobereceipt.cpp src/media/decodedprobereader.cpp)
set_target_properties(sceneforge_probe_contract PROPERTIES AUTOMOC OFF)
target_link_libraries(sceneforge_probe_contract PUBLIC Qt6::Core)
add_library(sceneforge_sequence_probe STATIC src/platform/mediaworkerprocessguard.cpp src/media/mediaworkerclient.cpp src/media/decodedwavesnapshot.cpp
    src/media/decodedmediaprobeclient.cpp src/media/sequencemediaprobe.cpp
    src/media/sequencemediasession.cpp src/media/sequenceaudioreader.cpp
    src/media/sequencerendersnapshot.cpp src/media/sequencerendercodec.cpp
    src/media/sequencerenderrequest.cpp src/media/sequencemixsnapshot.cpp
    src/media/sequencepicture.cpp src/media/sequencepicturesnapshot.cpp src/media/sequencevideocolor.cpp
    src/media/sequencepicturecache.cpp src/media/sequencecacheidentity.cpp)
set_target_properties(sceneforge_sequence_probe PROPERTIES AUTOMOC OFF)
target_link_libraries(sceneforge_sequence_probe PUBLIC sceneforge_core sceneforge_probe_contract)
add_library(sceneforge_sequence_ui STATIC src/media/sequencesourcecontroller.h src/media/sequencesourcecontroller.cpp
    src/media/sequencepreviewplan.cpp src/media/sequencepreviewjob.cpp
    src/media/sequencepreviewcontroller.h src/media/sequencepreviewcontroller.cpp)
set_target_properties(sceneforge_sequence_ui PROPERTIES AUTOMOC ON)
target_link_libraries(sceneforge_sequence_ui PUBLIC sceneforge_sequence_probe)
target_link_libraries(SceneForge PRIVATE sceneforge_sequence_ui)
if(BUILD_TESTING)
    add_executable(SequencePictureCacheTests tests/sequencepicturecachetests.cpp)
    set_target_properties(SequencePictureCacheTests PROPERTIES AUTOMOC OFF)
    target_link_libraries(SequencePictureCacheTests PRIVATE sceneforge_sequence_probe)
    target_compile_options(SequencePictureCacheTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_test(NAME SequencePictureCacheTests COMMAND SequencePictureCacheTests)
    set_tests_properties(SequencePictureCacheTests PROPERTIES TIMEOUT 30
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
endif()
if(MINGW)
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
foreach(component avcodec avformat avutil swresample)
    if(NOT EXISTS "${SCENEFORGE_FFMPEG_PREFIX}/lib/lib${component}.dll.a")
        message(FATAL_ERROR "Missing FFmpeg import library: ${component}")
    endif()
endforeach()
add_library(sceneforge_media_probe STATIC
    src/media/decodedmediaprobe.cpp src/media/decodedmediaprobe.h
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
    "${SCENEFORGE_FFMPEG_PREFIX}/lib/libswresample.dll.a")
target_compile_options(sceneforge_media_probe PRIVATE -Wall -Wextra -Wpedantic -Werror)
add_executable(SceneForgeMediaProbeWorker src/workers/mediaprobemain.cpp src/workers/mediaprobebudget.cpp)
set_target_properties(SceneForgeMediaProbeWorker PROPERTIES AUTOMOC OFF)
set_target_properties(SceneForgeMediaProbeWorker PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/media-probe")
target_include_directories(SceneForgeMediaProbeWorker SYSTEM PRIVATE "${SCENEFORGE_FFMPEG_PREFIX}/include")
target_link_libraries(SceneForgeMediaProbeWorker PRIVATE sceneforge_media_probe)
target_compile_options(SceneForgeMediaProbeWorker PRIVATE -Wall -Wextra -Wpedantic -Werror)
add_custom_command(TARGET SceneForgeMediaProbeWorker POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${SCENEFORGE_FFMPEG_PREFIX}/bin/avcodec-62.dll"
        "${SCENEFORGE_FFMPEG_PREFIX}/bin/avformat-62.dll"
        "${SCENEFORGE_FFMPEG_PREFIX}/bin/avutil-60.dll"
        "${SCENEFORGE_FFMPEG_PREFIX}/bin/swresample-6.dll"
        "$<TARGET_FILE_DIR:SceneForgeMediaProbeWorker>")
add_dependencies(SceneForge SceneForgeMediaProbeWorker)
if(BUILD_TESTING)
    add_executable(SequenceEditorTests tests/sequenceeditortests.cpp)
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
endif()
