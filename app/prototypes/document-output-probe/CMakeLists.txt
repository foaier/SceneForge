cmake_minimum_required(VERSION 3.21)
project(SceneForgeDocumentOutputProbe LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
find_package(Qt6 REQUIRED COMPONENTS Gui)
find_package(libzip 1.12.1 EXACT CONFIG REQUIRED)
find_package(PDFium CONFIG REQUIRED)
if(NOT PDFium_VERSION STREQUAL "160.0.8179.0")
    message(FATAL_ERROR "Validated PDFium 160.0.8179.0 is required")
endif()
add_executable(DocumentOutputProbe
    outputtests.cpp
    ../../src/documents/exportdocument.cpp
    ../../src/documents/writers/docxwriter.cpp
    ../../src/documents/writers/pdfwriter.cpp
    ../../src/documents/readers/boundedzipreader.cpp
    ../../src/documents/readers/docxreader.cpp
    ../../src/documents/readers/pdftextreader.cpp
)
target_link_libraries(DocumentOutputProbe PRIVATE Qt6::Gui libzip::zip pdfium)
if(WIN32)
    add_custom_command(TARGET DocumentOutputProbe POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:pdfium> $<TARGET_FILE_DIR:DocumentOutputProbe>)
endif()
include(CTest)
add_test(NAME DocumentOutputProbe COMMAND DocumentOutputProbe "${CMAKE_CURRENT_BINARY_DIR}/samples")
set_tests_properties(DocumentOutputProbe PROPERTIES TIMEOUT 60
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
