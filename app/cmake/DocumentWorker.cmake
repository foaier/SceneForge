# 已验证的原生读取依赖只链接到工作进程，应用主进程不加载文档解析器。
find_package(libzip 1.12.1 EXACT CONFIG REQUIRED)
find_package(ZLIB 1.4 EXACT REQUIRED)
find_package(PDFium CONFIG REQUIRED)
if(NOT PDFium_VERSION STREQUAL "160.0.8179.0")
    message(FATAL_ERROR "Document import requires validated PDFium 160.0.8179.0")
endif()
if(WIN32)
    file(SHA256 "${PDFium_LIBRARY}" pdfium_hash)
    if(NOT pdfium_hash STREQUAL "b9324fe77556753e24443b8ff1d03b39a3aa01ccd6e56e7debb82922438e8965")
        message(FATAL_ERROR "PDFium DLL differs from the validated Windows x64 build")
    endif()
endif()
add_executable(SceneForgeDocumentWorker
    src/documents/documentworker.cpp
    src/documents/readers/boundedzipreader.cpp
    src/documents/readers/docxreader.cpp
    src/documents/readers/pdftextreader.cpp
    src/documents/readers/fountainreader.cpp
    src/documents/readers/fdxreader.cpp
)
target_link_libraries(SceneForgeDocumentWorker PRIVATE Qt6::Core libzip::zip ZLIB::ZLIB pdfium)
if(WIN32)
    add_custom_command(TARGET SceneForgeDocumentWorker POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:pdfium> $<TARGET_FILE_DIR:SceneForgeDocumentWorker>
    )
endif()
add_custom_target(SceneForgeDocumentNotices ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/licenses/documents"
        "$<TARGET_FILE_DIR:SceneForgeDocumentWorker>/licenses/documents"
    DEPENDS SceneForgeDocumentWorker
)
add_dependencies(SceneForge SceneForgeDocumentWorker SceneForgeDocumentNotices)
