cmake_minimum_required(VERSION 3.21)
project(SceneForgeNativeAudioProbe LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
find_package(Qt6 REQUIRED COMPONENTS Core)
qt_add_executable(SceneForgeNativeAudioProbe
    nativeaudiotests.cpp
    encodedfixture.cpp
    ../../src/platform/nativeaudiodecoder.cpp
    ../../src/media/waveaudio.cpp
)
target_link_libraries(SceneForgeNativeAudioProbe PRIVATE Qt6::Core)
if(WIN32)
    target_link_libraries(SceneForgeNativeAudioProbe PRIVATE mfplat mfreadwrite mfuuid ole32)
endif()
enable_testing()
add_test(NAME NativeAudioProbe COMMAND SceneForgeNativeAudioProbe)
set_tests_properties(NativeAudioProbe PROPERTIES TIMEOUT 60
    ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
