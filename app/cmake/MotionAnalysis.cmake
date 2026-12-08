# 运动分析算法仅进入独立进程，主程序与作品模型不加载 OpenCV。
target_sources(sceneforge_core PRIVATE src/project/sequencemotioninputplan.cpp src/media/framemotion.cpp
    src/project/sequencemotiontrack.cpp src/project/sequencemotiontrackcodec.cpp src/project/sequencemotionbinding.cpp
    src/project/sequencemotiongeometry.cpp src/media/motionframe.cpp)
target_sources(sceneforge_sequence_probe PRIVATE src/media/sequencemotionrequest.cpp)
target_sources(sceneforge_sequence_ui PRIVATE src/media/sequencemotionjob.cpp
    src/media/sequencemotioncontroller.h src/media/sequencemotioncontroller.cpp)
if(BUILD_TESTING)
    add_executable(SequenceMotionEffectTests tests/sequencemotioneffecttests.cpp)
    set_target_properties(SequenceMotionEffectTests PROPERTIES AUTOMOC OFF)
    target_link_libraries(SequenceMotionEffectTests PRIVATE sceneforge_core)
    target_compile_options(SequenceMotionEffectTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_test(NAME SequenceMotionEffectTests COMMAND SequenceMotionEffectTests)
    set_tests_properties(SequenceMotionEffectTests PROPERTIES TIMEOUT 90
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(SequenceMotionStorageTests tests/sequencemotionstoragetests.cpp)
    set_target_properties(SequenceMotionStorageTests PROPERTIES AUTOMOC OFF)
    target_link_libraries(SequenceMotionStorageTests PRIVATE sceneforge_core)
    target_compile_options(SequenceMotionStorageTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_test(NAME SequenceMotionStorageTests COMMAND SequenceMotionStorageTests)
    set_tests_properties(SequenceMotionStorageTests PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
endif()
set(SCENEFORGE_OPENCV_PREFIX "" CACHE PATH "Validated OpenCV 4.12.0 installation for motion analysis")
if(NOT SCENEFORGE_OPENCV_PREFIX)
    message(STATUS "Motion analysis worker unavailable: SCENEFORGE_OPENCV_PREFIX is not configured")
    return()
endif()
if(NOT WIN32 OR NOT MINGW OR NOT TARGET sceneforge_sequence_video)
    message(FATAL_ERROR "Motion analysis requires the validated Windows MinGW sequence engine")
endif()
get_filename_component(motion_build_root "${SCENEFORGE_OPENCV_PREFIX}" DIRECTORY)
set(motion_receipt "${motion_build_root}/sceneforge-build-receipt.json")
file(READ "${motion_receipt}" motion_build_receipt)
string(JSON motion_core_commit GET "${motion_build_receipt}" sources 0 commit)
string(JSON motion_contrib_commit GET "${motion_build_receipt}" sources 1 commit)
if(NOT motion_core_commit STREQUAL "49486f61fb25722cbcf586b7f4320921d46fb38e"
    OR NOT motion_contrib_commit STREQUAL "d943e1d61c8bc556a13783e1546ee7c1a9e0b1cf")
    message(FATAL_ERROR "Motion analysis requires the reviewed fixed OpenCV and contrib sources")
endif()
find_package(OpenCV 4.12.0 EXACT REQUIRED COMPONENTS core imgproc video tracking CONFIG
    PATHS "${SCENEFORGE_OPENCV_PREFIX}/x64/mingw/lib" NO_DEFAULT_PATH)
add_library(sceneforge_frame_motion STATIC src/media/framemotionanalysis.cpp)
set_target_properties(sceneforge_frame_motion PROPERTIES AUTOMOC OFF)
target_include_directories(sceneforge_frame_motion SYSTEM PRIVATE "${SCENEFORGE_OPENCV_PREFIX}/include")
target_link_libraries(sceneforge_frame_motion PUBLIC Qt6::Gui PRIVATE opencv_core opencv_imgproc opencv_video opencv_tracking)
target_compile_options(sceneforge_frame_motion PRIVATE -Wall -Wextra -Wpedantic -Werror)
add_executable(SceneForgeMotionWorker src/workers/sequencemotionmain.cpp src/workers/mediaprobebudget.cpp src/media/sequencemotionrender.cpp)
set_target_properties(SceneForgeMotionWorker PROPERTIES AUTOMOC OFF RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/sequence-motion")
set_property(TARGET SceneForgeMotionWorker APPEND PROPERTY LINK_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/BundleSequenceWorker.cmake" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/BundleMotionWorker.cmake")
target_include_directories(SceneForgeMotionWorker SYSTEM PRIVATE "${SCENEFORGE_OPENCV_PREFIX}/include"
    "${SCENEFORGE_MLT_SOURCE}/src" "${SCENEFORGE_MLT_SOURCE}/src/mlt++" "${SCENEFORGE_MLT_BUILD}/src/framework")
target_link_libraries(SceneForgeMotionWorker PRIVATE sceneforge_sequence_video sceneforge_frame_motion sceneforge_mlt sceneforge_mlt++ opencv_core)
target_compile_options(SceneForgeMotionWorker PRIVATE -Wall -Wextra -Wpedantic -Werror)
add_custom_command(TARGET SceneForgeMotionWorker POST_BUILD
    COMMAND ${CMAKE_COMMAND} "-DWORKER=$<TARGET_FILE:SceneForgeMotionWorker>" "-DMLT_BUILD=${SCENEFORGE_MLT_BUILD}"
        "-DQT_BIN=$<TARGET_FILE_DIR:Qt6::Core>" "-DTOOLCHAIN_BIN=${sequence_toolchain_bin}" "-DOBJDUMP=${CMAKE_OBJDUMP}"
        "-DFFMPEG_BIN=${SCENEFORGE_FFMPEG_PREFIX}/bin" "-DOPENCV_PREFIX=${SCENEFORGE_OPENCV_PREFIX}"
        "-DOPENCV_RECEIPT=${motion_receipt}" -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/BundleMotionWorker.cmake" VERBATIM)
add_dependencies(SceneForge SceneForgeMotionWorker)
if(BUILD_TESTING)
    add_executable(FrameMotionAnalysisTests tests/framemotionanalysistests.cpp)
    set_target_properties(FrameMotionAnalysisTests PROPERTIES AUTOMOC OFF)
    target_include_directories(FrameMotionAnalysisTests SYSTEM PRIVATE "${SCENEFORGE_OPENCV_PREFIX}/include")
    target_link_libraries(FrameMotionAnalysisTests PRIVATE sceneforge_frame_motion opencv_core opencv_imgproc)
    target_compile_options(FrameMotionAnalysisTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_test(NAME FrameMotionAnalysisTests COMMAND FrameMotionAnalysisTests)
    set_tests_properties(FrameMotionAnalysisTests PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${SCENEFORGE_OPENCV_PREFIX}/x64/mingw/bin;PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(SequenceMotionTests tests/sequencemotiontests.cpp)
    set_target_properties(SequenceMotionTests PROPERTIES AUTOMOC OFF)
    target_link_libraries(SequenceMotionTests PRIVATE sceneforge_sequence_ui)
    target_compile_options(SequenceMotionTests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_dependencies(SequenceMotionTests SceneForgeMotionWorker SceneForgeMediaProbeWorker SceneForgePictureWorker)
    add_test(NAME SequenceMotionTests COMMAND SequenceMotionTests "$<TARGET_FILE:SceneForgeMediaProbeWorker>"
        "$<TARGET_FILE:SceneForgeMotionWorker>" "${SCENEFORGE_FFMPEG_PREFIX}/bin/ffmpeg.exe")
    set_tests_properties(SequenceMotionTests PROPERTIES TIMEOUT 240 RUN_SERIAL TRUE
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
endif()
