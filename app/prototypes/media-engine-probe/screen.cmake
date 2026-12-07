# Qt Quick 呈现原型单独启用，不向 core 检查或产品主工程增加 GUI 依赖。
find_package(Qt6 REQUIRED COMPONENTS Core Gui Quick QuickControls2 Test)
add_executable(SceneForgeDxgiProbe dxgiprobe.cpp)
target_link_libraries(SceneForgeDxgiProbe PRIVATE Qt6::Core dxgi user32)
target_compile_options(SceneForgeDxgiProbe PRIVATE -Wall -Wextra -Wpedantic -Werror)
qt_add_executable(SceneForgeMediaScreenProbe
    screenmain.cpp screenframe.cpp screenframe.h screensession.cpp screensession.h
    screenframequeue.cpp screenframequeue.h
    screenqueuechecks.cpp screenqueuechecks.h
    quadprobevideo.cpp quadprobevideo.h
    proxycatalog.cpp proxycatalog.h
    proxycatalogchecks.cpp proxycatalogchecks.h
    screencontroller.cpp screencontroller.h screenchecks.cpp screenchecks.h
    deviceplaybackgraph.cpp deviceplaybackgraph.h framesampleclock.cpp rationalwaveproducer.cpp
    ../../src/media/waveaudio.cpp ../../src/media/pcmsample.cpp ../../src/platform/pcmaudiostream.cpp)
set_target_properties(SceneForgeMediaScreenProbe PROPERTIES AUTOMOC ON)
target_include_directories(SceneForgeMediaScreenProbe SYSTEM PRIVATE
    "${MLT_SOURCE}/src" "${MLT_SOURCE}/src/mlt++" "${MLT_BUILD}/src/framework")
target_link_libraries(SceneForgeMediaScreenProbe PRIVATE probe_mlt++ probe_mlt
    Qt6::Core Qt6::Gui Qt6::Quick Qt6::QuickControls2 Qt6::Test winmm)
target_compile_options(SceneForgeMediaScreenProbe PRIVATE -Wall -Wextra -Wpedantic -Werror)
qt_add_resources(SceneForgeMediaScreenProbe screen_qml PREFIX "/" FILES ScreenPreview.qml)
set(screen_scenarios 24000 30000 60000 long_60000 queue)
if(PROBE_PLUS)
    list(APPEND screen_scenarios quad proxy proxy_identity)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME MediaProxy_registration COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/check-proxy-catalog.py"
        --ffmpeg "${FFMPEG_PREFIX}/bin/ffmpeg.exe" --build "${CMAKE_CURRENT_BINARY_DIR}")
    set_tests_properties(MediaProxy_registration PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE
        ENVIRONMENT "PYTHONDONTWRITEBYTECODE=1")
endif()
foreach(scenario IN LISTS screen_scenarios)
    set(rate ${scenario})
    set(mode --check)
    set(timeout 60)
    if(scenario STREQUAL "long_60000")
        set(rate 60000)
        set(mode --long-check)
        set(timeout 120)
    endif()
    if(scenario STREQUAL "quad" OR scenario STREQUAL "proxy")
        set(rate 60000)
        set(mode --${scenario}-check)
    endif()
    if(scenario STREQUAL "proxy_identity")
        add_test(NAME MediaScreen_proxy_identity COMMAND SceneForgeMediaScreenProbe --proxy-identity-check)
    elseif(scenario STREQUAL "queue")
        add_test(NAME MediaScreen_queue COMMAND SceneForgeMediaScreenProbe --queue-check)
    else()
        add_test(NAME MediaScreen_${scenario} COMMAND SceneForgeMediaScreenProbe
            ${mode} ${rate} "${CMAKE_CURRENT_BINARY_DIR}/screen-${scenario}")
    endif()
    set_tests_properties(MediaScreen_${scenario} PROPERTIES TIMEOUT ${timeout} RUN_SERIAL TRUE
        ENVIRONMENT "MLT_REPOSITORY=${MLT_BUILD}/out/lib/mlt;MLT_DATA=${MLT_BUILD}/out/share/mlt;MLT_PROFILES_PATH=${MLT_BUILD}/out/share/mlt/profiles;QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software"
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${MLT_BUILD}/out;PATH=path_list_prepend:${FFMPEG_PREFIX}/bin;PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
endforeach()
