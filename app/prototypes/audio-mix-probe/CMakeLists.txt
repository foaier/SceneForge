cmake_minimum_required(VERSION 3.21)
project(SceneForgeAudioMixProbe LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
find_package(Qt6 REQUIRED COMPONENTS Core)
qt_add_executable(SceneForgeAudioMixProbe
    mixtests.cpp
    ../../src/media/pcmresampler.cpp
    ../../src/media/pcmresampler.h
    ../../src/media/pcmmixer.cpp
    ../../src/media/pcmmixer.h
    ../../src/media/pcmmixrenderer.cpp
    ../../src/media/pcmmixrenderer.h
)
target_link_libraries(SceneForgeAudioMixProbe PRIVATE Qt6::Core)
enable_testing()
add_test(NAME PcmMixProbe COMMAND SceneForgeAudioMixProbe)
set_tests_properties(PcmMixProbe PROPERTIES TIMEOUT 30
    ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
