#include <zip.h>

#include <array>
#include <iostream>
#include <string>

int main(int argc, char* argv[])
{
    if (argc != 2) {
        std::cerr << "用法: SceneForgeLibzipSmoke <DOCX 文件>\n";
        return 2;
    }

    int errorCode = 0;
    zip_t* archive = zip_open(argv[1], ZIP_RDONLY, &errorCode);
    if (archive == nullptr) {
        std::cerr << "无法打开 DOCX ZIP 包，错误码: " << errorCode << '\n';
        return 1;
    }

    const zip_int64_t entryCount = zip_get_num_entries(archive, 0);
    const zip_int64_t documentIndex = zip_name_locate(archive, "word/document.xml", 0);
    if (documentIndex < 0) {
        zip_close(archive);
        std::cerr << "DOCX 包中缺少 word/document.xml。\n";
        return 1;
    }

    zip_file_t* document = zip_fopen_index(archive, static_cast<zip_uint64_t>(documentIndex), 0);
    if (document == nullptr) {
        zip_close(archive);
        std::cerr << "无法读取 word/document.xml。\n";
        return 1;
    }

    std::string xml;
    std::array<char, 4096> buffer{};
    for (;;) {
        const zip_int64_t count = zip_fread(document, buffer.data(), buffer.size());
        if (count < 0) {
            zip_fclose(document);
            zip_close(archive);
            std::cerr << "读取 word/document.xml 时发生错误。\n";
            return 1;
        }
        if (count == 0) {
            break;
        }
        xml.append(buffer.data(), static_cast<std::size_t>(count));
    }

    zip_fclose(document);
    zip_close(archive);

    const bool containsTable = xml.find("<w:tbl>") != std::string::npos;
    const bool containsRevision = xml.find("<w:ins") != std::string::npos;
    std::cout << "ZIP entries=" << entryCount
              << ", document.xml bytes=" << xml.size()
              << ", table=" << (containsTable ? "yes" : "no")
              << ", revision=" << (containsRevision ? "yes" : "no")
              << '\n';
    return containsTable && containsRevision ? 0 : 1;
}
