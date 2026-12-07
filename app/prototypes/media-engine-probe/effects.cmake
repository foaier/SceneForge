find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_executable(SceneForgeMediaEffectProbe effectmain.cpp effectgraph.cpp effectgraph.h)
target_include_directories(SceneForgeMediaEffectProbe SYSTEM PRIVATE
    "${MLT_SOURCE}/src" "${MLT_SOURCE}/src/mlt++" "${MLT_BUILD}/src/framework")
target_link_libraries(SceneForgeMediaEffectProbe PRIVATE probe_mlt++ probe_mlt Qt6::Core)
target_compile_options(SceneForgeMediaEffectProbe PRIVATE -Wall -Wextra -Wpedantic -Werror)
option(PROBE_OPENCV "Enable isolated OpenCV tracking and translation stabilization checks" OFF)
set(probe_effects mask motion stabilize)
if(PROBE_OPENCV)
    find_package(OpenCV 4.12.0 EXACT REQUIRED COMPONENTS core imgproc tracking)
    target_sources(SceneForgeMediaEffectProbe PRIVATE motionanalysis.cpp motionanalysis.h)
    target_include_directories(SceneForgeMediaEffectProbe SYSTEM PRIVATE ${OpenCV_INCLUDE_DIRS})
    target_link_libraries(SceneForgeMediaEffectProbe PRIVATE ${OpenCV_LIBS})
    target_compile_definitions(SceneForgeMediaEffectProbe PRIVATE SCENEFORGE_PROBE_OPENCV=1)
    list(APPEND probe_effects tracking stabilize_analysis)
endif()
foreach(effect IN LISTS probe_effects)
    add_test(NAME MediaEffect_${effect} COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/check-effects.py" --probe "$<TARGET_FILE:SceneForgeMediaEffectProbe>"
        --ffmpeg "${FFMPEG_PREFIX}/bin/ffmpeg.exe" --build "${CMAKE_CURRENT_BINARY_DIR}" --kind ${effect})
    set_tests_properties(MediaEffect_${effect} PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE
        ENVIRONMENT "PYTHONDONTWRITEBYTECODE=1;MLT_REPOSITORY=${MLT_BUILD}/out/lib/mlt;MLT_DATA=${MLT_BUILD}/out/share/mlt;MLT_PROFILES_PATH=${MLT_BUILD}/out/share/mlt/profiles"
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${MLT_BUILD}/out;PATH=path_list_prepend:${FFMPEG_PREFIX}/bin;PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    if(PROBE_OPENCV)
        set_property(TEST MediaEffect_${effect} APPEND PROPERTY ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:$<TARGET_FILE_DIR:opencv_core>")
    endif()
endforeach()
