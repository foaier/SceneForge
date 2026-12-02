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
option(SCENEFORGE_BUILD_DOCX_PROBE "Build the bounded DOCX structure probe" OFF)
if(SCENEFORGE_BUILD_LIBZIP_SMOKE OR SCENEFORGE_BUILD_DOCX_PROBE)
    find_package(libzip 1.12.1 EXACT CONFIG REQUIRED)
endif()
if(SCENEFORGE_BUILD_LIBZIP_SMOKE)
    add_executable(SceneForgeLibzipSmoke
        libzip_read_smoke.cpp
    )
    target_link_libraries(SceneForgeLibzipSmoke PRIVATE libzip::zip)
endif()

if(SCENEFORGE_BUILD_DOCX_PROBE)
    add_library(sceneforge_docx_probe_reader STATIC
        ../../src/documents/readers/boundedzipreader.h
        ../../src/documents/readers/boundedzipreader.cpp
        ../../src/documents/readers/docxreader.h
        ../../src/documents/readers/docxreader.cpp
    )
    target_include_directories(sceneforge_docx_probe_reader PUBLIC ../../src/documents/readers)
    target_link_libraries(sceneforge_docx_probe_reader PUBLIC Qt6::Core PRIVATE libzip::zip)
    add_executable(SceneForgeDocxProbe docx_probe.cpp)
    target_link_libraries(SceneForgeDocxProbe PRIVATE sceneforge_docx_probe_reader)
    include(CTest)
    if(BUILD_TESTING)
        find_package(Python3 REQUIRED COMPONENTS Interpreter)
        add_executable(SceneForgeDocxProbeTests docx_probe_tests.cpp)
        target_link_libraries(SceneForgeDocxProbeTests PRIVATE sceneforge_docx_probe_reader)
        set(docx_fixture_directory "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/docx")
        set(docx_boundary_directory "${CMAKE_CURRENT_BINARY_DIR}/docx-boundary-fixtures")
        add_test(NAME DocxBoundaryFixtures COMMAND ${Python3_EXECUTABLE}
            "${CMAKE_CURRENT_SOURCE_DIR}/generate_docx_boundary_samples.py"
            "${docx_fixture_directory}/representative.docx" "${docx_boundary_directory}")
        set_tests_properties(DocxBoundaryFixtures PROPERTIES FIXTURES_SETUP DocxBoundaries TIMEOUT 30)
        add_test(NAME DocxProbeTests COMMAND SceneForgeDocxProbeTests
            "${docx_fixture_directory}" "${docx_boundary_directory}")
        set_tests_properties(DocxProbeTests PROPERTIES FIXTURES_REQUIRED DocxBoundaries TIMEOUT 30
            ENVIRONMENT "PATH=$<TARGET_FILE_DIR:Qt6::Core>\;$ENV{PATH}")
    endif()
endif()

option(SCENEFORGE_BUILD_PDFIUM_PROBE "Build the isolated native PDF text probe" OFF)
if(SCENEFORGE_BUILD_PDFIUM_PROBE)
    find_package(PDFium CONFIG REQUIRED)
    if(NOT PDFium_VERSION STREQUAL "160.0.8179.0")
        message(FATAL_ERROR "This probe is validated with PDFium 160.0.8179.0 only")
    endif()

    add_library(sceneforge_pdfium_probe_reader STATIC
        ../../src/documents/readers/pdftextreader.h
        ../../src/documents/readers/pdftextreader.cpp
    )
    target_include_directories(sceneforge_pdfium_probe_reader PUBLIC ../../src/documents/readers)
    target_link_libraries(sceneforge_pdfium_probe_reader PUBLIC Qt6::Core PRIVATE pdfium)

    add_executable(SceneForgePdfiumTextProbe pdfium_text_probe.cpp)
    target_link_libraries(SceneForgePdfiumTextProbe PRIVATE sceneforge_pdfium_probe_reader)
    if(WIN32)
        add_custom_command(TARGET SceneForgePdfiumTextProbe POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_FILE:pdfium> $<TARGET_FILE_DIR:SceneForgePdfiumTextProbe>
        )
    endif()

    include(CTest)
    if(BUILD_TESTING)
        find_package(Python3 REQUIRED COMPONENTS Interpreter)
        add_executable(SceneForgePdfiumTextTests pdfium_text_tests.cpp)
        target_link_libraries(SceneForgePdfiumTextTests PRIVATE sceneforge_pdfium_probe_reader)
        add_dependencies(SceneForgePdfiumTextTests SceneForgePdfiumTextProbe)
        if(WIN32)
            add_custom_command(TARGET SceneForgePdfiumTextTests POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    $<TARGET_FILE:pdfium> $<TARGET_FILE_DIR:SceneForgePdfiumTextTests>
            )
        endif()
        set(pdf_fixture_directory "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/pdf")
        set(pdf_boundary_directory "${CMAKE_CURRENT_BINARY_DIR}/boundary-fixtures")
        add_test(NAME PdfiumBoundaryFixtures COMMAND ${Python3_EXECUTABLE}
            "${CMAKE_CURRENT_SOURCE_DIR}/generate_pdf_boundary_samples.py"
            "${pdf_fixture_directory}" "${pdf_boundary_directory}")
        set_tests_properties(PdfiumBoundaryFixtures PROPERTIES
            FIXTURES_SETUP PdfiumBoundaries TIMEOUT 30)
        add_test(NAME PdfiumTextTests COMMAND SceneForgePdfiumTextTests
            "${pdf_fixture_directory}" "${pdf_boundary_directory}"
            $<TARGET_FILE:SceneForgePdfiumTextProbe>)
        set_tests_properties(PdfiumTextTests PROPERTIES
            FIXTURES_REQUIRED PdfiumBoundaries TIMEOUT 30
            ENVIRONMENT "PATH=$<TARGET_FILE_DIR:Qt6::Core>\;$ENV{PATH}")
    endif()
endif()
