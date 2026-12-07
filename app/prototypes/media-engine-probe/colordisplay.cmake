add_executable(SceneForgeColorDisplayProbe colordisplaymain.cpp colordisplaysource.cpp
    colordisplaysource.h colordisplaytransform.cpp colordisplaytransform.h)
target_include_directories(SceneForgeColorDisplayProbe SYSTEM PRIVATE "${MLT_SOURCE}/src"
    "${MLT_SOURCE}/src/mlt++" "${MLT_BUILD}/src/framework" "${FFMPEG_PREFIX}/include")
target_link_libraries(SceneForgeColorDisplayProbe PRIVATE probe_mlt++ probe_mlt Qt6::Core
    "${FFMPEG_PREFIX}/lib/libavfilter.dll.a" "${FFMPEG_PREFIX}/lib/libavformat.dll.a"
    "${FFMPEG_PREFIX}/lib/libavutil.dll.a")
target_compile_options(SceneForgeColorDisplayProbe PRIVATE -Wall -Wextra -Wpedantic -Werror)
foreach(scenario sdr pq hlg mixed)
    add_test(NAME MediaColorDisplay_${scenario} COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/check-color-display.py" --probe "$<TARGET_FILE:SceneForgeColorDisplayProbe>"
        --ffmpeg "${FFMPEG_PREFIX}/bin/ffmpeg.exe" --build "${CMAKE_CURRENT_BINARY_DIR}" --kind ${scenario})
    set_tests_properties(MediaColorDisplay_${scenario} PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE
        ENVIRONMENT "PYTHONDONTWRITEBYTECODE=1;MLT_REPOSITORY=${MLT_BUILD}/out/lib/mlt;MLT_DATA=${MLT_BUILD}/out/share/mlt;MLT_PROFILES_PATH=${MLT_BUILD}/out/share/mlt/profiles"
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${MLT_BUILD}/out;PATH=path_list_prepend:${FFMPEG_PREFIX}/bin;PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
endforeach()
if(PROBE_SCREEN)
    add_executable(SceneForgeColorDisplayScreen colordisplayscreen.cpp screenframe.cpp screenframe.h)
    set_target_properties(SceneForgeColorDisplayScreen PROPERTIES AUTOMOC ON)
    target_include_directories(SceneForgeColorDisplayScreen SYSTEM PRIVATE "${MLT_SOURCE}/src"
        "${MLT_SOURCE}/src/mlt++" "${MLT_BUILD}/src/framework")
    target_link_libraries(SceneForgeColorDisplayScreen PRIVATE probe_mlt++ probe_mlt Qt6::Quick Qt6::Test)
    target_compile_options(SceneForgeColorDisplayScreen PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
