cmake_minimum_required(VERSION 3.21)
project(SceneForgeGesProbe LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT WIN32 OR NOT MINGW)
    message(FATAL_ERROR "This experiment currently has Windows/MinGW evidence only")
endif()
set(GST_PREFIX "${CMAKE_CURRENT_SOURCE_DIR}/../../build/media-deps/gstreamer-1.28.0-mingw-portable"
    CACHE PATH "Pinned portable GStreamer/GES SDK")
get_filename_component(GST_PREFIX "${GST_PREFIX}" ABSOLUTE)
add_executable(SceneForgeGesProbe main.cpp gespreview.cpp gespreview.h picturechecks.cpp picturechecks.h
    rawdecodechecks.cpp rawdecodechecks.h timelineyuvchecks.cpp timelineyuvchecks.h)
target_compile_options(SceneForgeGesProbe PRIVATE -Wall -Wextra -Wpedantic -Werror)
# Qt 工具链使用 MSVCRT，而官方 SDK 的同名 C++ 运行库使用 UCRT。
# 原型静态链接自身编译器运行库，只经 GES/GStreamer C API 交换库管理的对象。
# 此隔离仅适用于独立原型，不代表现有 Qt 产品已能进程内混用两套运行库。
target_link_options(SceneForgeGesProbe PRIVATE -static-libgcc -static-libstdc++)
target_include_directories(SceneForgeGesProbe SYSTEM PRIVATE
    "${GST_PREFIX}/include/gstreamer-1.0"
    "${GST_PREFIX}/include/glib-2.0" "${GST_PREFIX}/lib/glib-2.0/include")
foreach(component ges-1.0 gstapp-1.0 gstvideo-1.0 gstreamer-1.0 gobject-2.0 glib-2.0)
    find_library(ges_library_${component} NAMES ${component} PATHS "${GST_PREFIX}/lib" NO_DEFAULT_PATH REQUIRED)
    target_link_libraries(SceneForgeGesProbe PRIVATE "${ges_library_${component}}")
endforeach()
enable_testing()
get_filename_component(fixtures "${CMAKE_CURRENT_SOURCE_DIR}/../../build/media-engine-avformat-probe/fixtures" ABSOLUTE)
foreach(scenario ffv1 h264 ffv1_markers h264_markers lifecycle raw_ffv1 raw_h264 timeline_yuv_ffv1 timeline_yuv_h264)
    add_test(NAME GesEngine_${scenario} COMMAND SceneForgeGesProbe ${scenario} "${fixtures}")
    set_tests_properties(GesEngine_${scenario} PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE
        ENVIRONMENT "GST_REGISTRY=${CMAKE_CURRENT_BINARY_DIR}/registry.bin;GST_PLUGIN_SYSTEM_PATH=${GST_PREFIX}/lib/gstreamer-1.0;GST_PLUGIN_PATH=;GST_PLUGIN_SCANNER=${GST_PREFIX}/libexec/gstreamer-1.0/gst-plugin-scanner.exe"
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${GST_PREFIX}/bin")
endforeach()
foreach(scenario h264 h264_markers raw_h264 timeline_yuv_h264)
    add_test(NAME GesEngine_${scenario}_software COMMAND SceneForgeGesProbe ${scenario} "${fixtures}")
    set_tests_properties(GesEngine_${scenario}_software PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE
        ENVIRONMENT "GST_REGISTRY=${CMAKE_CURRENT_BINARY_DIR}/registry.bin;GST_PLUGIN_SYSTEM_PATH=${GST_PREFIX}/lib/gstreamer-1.0;GST_PLUGIN_PATH=;GST_PLUGIN_SCANNER=${GST_PREFIX}/libexec/gstreamer-1.0/gst-plugin-scanner.exe;GST_PLUGIN_FEATURE_RANK=avdec_h264:MAX"
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${GST_PREFIX}/bin")
endforeach()
get_property(ges_checks DIRECTORY PROPERTY TESTS)
foreach(check IN LISTS ges_checks)
    set_property(TEST ${check} APPEND PROPERTY ENVIRONMENT "G_DEBUG=fatal-criticals"
        "GST_REGISTRY_1_0=${CMAKE_CURRENT_BINARY_DIR}/registry.bin"
        "GST_PLUGIN_SYSTEM_PATH_1_0=${GST_PREFIX}/lib/gstreamer-1.0" "GST_PLUGIN_PATH_1_0="
        "GST_PLUGIN_SCANNER_1_0=${GST_PREFIX}/libexec/gstreamer-1.0/gst-plugin-scanner.exe")
    if(NOT check MATCHES "_software$")
        set_property(TEST ${check} APPEND PROPERTY ENVIRONMENT "GST_PLUGIN_FEATURE_RANK=")
    endif()
endforeach()
