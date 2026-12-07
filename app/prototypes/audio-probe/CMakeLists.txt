cmake_minimum_required(VERSION 3.21)
project(SceneForgeAudioProbe LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
find_package(Qt6 REQUIRED COMPONENTS Core)
qt_add_executable(SceneForgeAudioProbe
    audiotests.cpp
    ../../src/media/waveaudio.cpp
    ../../src/media/waveaudio.h
    ../../src/media/pcmsample.cpp
    ../../src/platform/pcmaudiooutput.cpp
    ../../src/platform/pcmaudiooutput.h
)
target_link_libraries(SceneForgeAudioProbe PRIVATE Qt6::Core)
if(WIN32)
    target_link_libraries(SceneForgeAudioProbe PRIVATE Winmm)
endif()
enable_testing()
add_test(NAME WaveAudioProbe COMMAND SceneForgeAudioProbe)
set_tests_properties(WaveAudioProbe PROPERTIES
    TIMEOUT 30
    ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
