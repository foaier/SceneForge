cmake_minimum_required(VERSION 3.21)

project(SceneForgeDocumentFormatProbe LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 REQUIRED COMPONENTS Gui)

add_executable(SceneForgePdfSampleGenerator
    generate_pdf_samples.cpp
)

target_link_libraries(SceneForgePdfSampleGenerator PRIVATE Qt6::Gui)

option(SCENEFORGE_BUILD_LIBZIP_SMOKE "Build the optional DOCX ZIP-reader probe" OFF)
if(SCENEFORGE_BUILD_LIBZIP_SMOKE)
    find_package(libzip CONFIG REQUIRED)

    add_executable(SceneForgeLibzipSmoke
        libzip_read_smoke.cpp
    )
    target_link_libraries(SceneForgeLibzipSmoke PRIVATE libzip::zip)
endif()
