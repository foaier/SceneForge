# 输出使用已经验证的 Qt Gui 与 libzip/zlib，独立进程不加载作品数据库。
add_executable(SceneForgeExportWorker
    src/documents/exportworker.cpp
    src/documents/exportdocument.cpp
    src/documents/writers/docxwriter.cpp
    src/documents/writers/pdfwriter.cpp
    src/documents/writers/fountainwriter.cpp
    src/documents/writers/fdxwriter.cpp
)
target_link_libraries(SceneForgeExportWorker PRIVATE Qt6::Gui libzip::zip ZLIB::ZLIB)
add_dependencies(SceneForge SceneForgeExportWorker)
