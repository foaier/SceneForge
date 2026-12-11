cmake_minimum_required(VERSION 3.24)
project(Rfc006NaturalMediaReview LANGUAGES CXX)

find_package(Qt6 6.11 REQUIRED COMPONENTS Core Gui)

add_executable(ChromaKeyNaturalMediaReview chromakey_main.cpp ../../src/media/chromakeyframe.cpp)
target_include_directories(ChromaKeyNaturalMediaReview PRIVATE ../../src/media)
target_link_libraries(ChromaKeyNaturalMediaReview PRIVATE Qt6::Gui)
target_compile_features(ChromaKeyNaturalMediaReview PRIVATE cxx_std_20)

add_executable(AudioNaturalMediaReview audio_main.cpp ../../src/media/pcmsignalanalysis.cpp ../../src/media/waveaudio.cpp)
target_include_directories(AudioNaturalMediaReview PRIVATE ../../src/media)
target_link_libraries(AudioNaturalMediaReview PRIVATE Qt6::Core)
target_compile_features(AudioNaturalMediaReview PRIVATE cxx_std_20)

if(MINGW)
    target_compile_options(ChromaKeyNaturalMediaReview PRIVATE -Wall -Wextra -Wpedantic -Werror)
    target_compile_options(AudioNaturalMediaReview PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
