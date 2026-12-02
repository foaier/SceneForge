#include "docxreader.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <iostream>
#include <stdexcept>

namespace {

void require(bool condition, const char* message)
{
    if (!condition) {
        throw std::runtime_error(message);
    }
}

QByteArray digest(const QString& path)
{
    QFile file(path);
    require(file.open(QIODevice::ReadOnly), "无法读取样例。");
    return QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256);
}

QString textOf(const sceneforge::documents::DocxInspection& document, const QString& kind = {})
{
    QStringList paragraphs;
    for (const auto& paragraph : document.paragraphs) {
        QString text;
        for (const auto& run : paragraph.runs) {
            if (kind.isEmpty() || run.kind == kind) {
                text += run.text;
            }
        }
        paragraphs.append(text);
    }
    return paragraphs.join(QLatin1Char('\n'));
}

void checkRepresentative(const sceneforge::documents::DocxInspection& document)
{
    require(document.succeeded() && document.paragraphs.size() == 16,
            "代表性 DOCX 读取失败或段落数量错误。");
    const auto text = textOf(document);
    require(text.contains(QStringLiteral("玛雅找到最后一卷胶片。"))
                && text.contains(QStringLiteral("The last reel is still here."))
                && text.contains(QStringLiteral("External source note")),
            "中文、对白或外部链接显示文字丢失。");
    require(textOf(document, QStringLiteral("inserted")).contains(QStringLiteral("the projector starts"))
                && textOf(document, QStringLiteral("deleted")).contains(QStringLiteral("the projector wakes")),
            "插入和删除修订未独立保留。");
    int tableParagraphs = 0;
    bool sceneStyle = false;
    for (const auto& paragraph : document.paragraphs) {
        tableParagraphs += paragraph.inTable ? 1 : 0;
        sceneStyle = sceneStyle || paragraph.styleId == QStringLiteral("SceneHeading");
    }
    require(tableParagraphs == 4 && sceneStyle, "表格段落或原始样式标识丢失。");
    for (const auto& code : {QStringLiteral("table_layout_requires_review"),
                             QStringLiteral("columns_require_review"),
                             QStringLiteral("revisions_not_accepted"),
                             QStringLiteral("external_relationship_not_fetched"),
                             QStringLiteral("header_footer_not_in_body")}) {
        require(document.warnings.contains(code), "复杂结构缺少校正提示。");
    }
}

} // 匿名命名空间

int main(int argc, char* argv[])
{
    QCoreApplication application(argc, argv);
    const auto arguments = application.arguments();
    if (arguments.size() != 3) {
        return 2;
    }
    try {
        using sceneforge::documents::inspectDocx;
        const QDir fixtures(arguments.at(1));
        const QDir boundaries(arguments.at(2));
        const auto source = fixtures.filePath(QStringLiteral("representative.docx"));
        const auto before = digest(source);
        const auto original = inspectDocx(source);
        checkRepresentative(original);
        for (const auto& name : {QStringLiteral("stored.docx"), QStringLiteral("deflated.docx"),
                                 QStringLiteral("prefix.docx"), QStringLiteral("relocated.docx"),
                                 QStringLiteral("unusual-extension.docx")}) {
            const auto document = inspectDocx(boundaries.filePath(name));
            checkRepresentative(document);
            require(textOf(document) == textOf(original), "容器或命名空间变化导致正文不一致。");
        }
        require(inspectDocx(boundaries.filePath(QStringLiteral("relocated.docx"))).mainPart
                    == QStringLiteral("word/story.xml"), "没有按包内关系定位主文档。");
        const auto unknown = inspectDocx(boundaries.filePath(QStringLiteral("unknown.docx")));
        require(unknown.succeeded() && unknown.warnings.contains(
                    QStringLiteral("unhandled_word_element:unknownFeature")),
                "未知 Word 构造被静默忽略。");
        const auto office = inspectDocx(fixtures.filePath(QStringLiteral("libreoffice-roundtrip.docx")));
        require(office.succeeded() && office.paragraphs.size() == 16
                    && textOf(office).contains(QStringLiteral("玛雅找到最后一卷胶片。"))
                    && textOf(office, QStringLiteral("deleted")).contains(QStringLiteral("the projector wakes")),
                "真实 Writer 往返文件的段落、中文或修订丢失。");

        const QList<QPair<QString, QString>> failures{
            {QStringLiteral("case-duplicate.docx"), QStringLiteral("duplicate_entry")},
            {QStringLiteral("traversal.docx"), QStringLiteral("unsafe_name")},
            {QStringLiteral("absolute.docx"), QStringLiteral("unsafe_name")},
            {QStringLiteral("backslash.docx"), QStringLiteral("unsafe_name")},
            {QStringLiteral("encoded.docx"), QStringLiteral("unsafe_name")},
            {QStringLiteral("symlink.docx"), QStringLiteral("symbolic_link")},
            {QStringLiteral("ratio.docx"), QStringLiteral("expansion_ratio_limit")},
            {QStringLiteral("bzip2.docx"), QStringLiteral("unsupported_compression")},
            {QStringLiteral("bad-xml.docx"), QStringLiteral("invalid_xml")},
            {QStringLiteral("dtd.docx"), QStringLiteral("xml_dtd")},
            {QStringLiteral("deep.docx"), QStringLiteral("xml_limit")},
            {QStringLiteral("unusual-extension-dtd.docx"), QStringLiteral("xml_dtd")},
            {QStringLiteral("unusual-extension-deep.docx"), QStringLiteral("xml_limit")},
            {QStringLiteral("wrong-root.docx"), QStringLiteral("invalid_document_root")},
            {QStringLiteral("no-body.docx"), QStringLiteral("invalid_document_body")},
            {QStringLiteral("duplicate-relation-id.docx"), QStringLiteral("invalid_relationship")},
            {QStringLiteral("ambiguous-main.docx"), QStringLiteral("ambiguous_main_part")},
            {QStringLiteral("missing-main.docx"), QStringLiteral("missing_or_unsafe_relationship")},
            {QStringLiteral("escaping-main.docx"), QStringLiteral("missing_or_unsafe_relationship")},
            {QStringLiteral("external-main.docx"), QStringLiteral("external_main_part")},
            {QStringLiteral("missing-related.docx"), QStringLiteral("missing_or_unsafe_relationship")},
            {QStringLiteral("macro-type.docx"), QStringLiteral("unsupported_document_type")},
            {QStringLiteral("not-docx.docx"), QStringLiteral("not_docx")},
            {QStringLiteral("missing.docx"), QStringLiteral("io")}
        };
        for (const auto& [name, code] : failures) {
            const auto result = inspectDocx(boundaries.filePath(name));
            if (result.succeeded() || result.errorCode != code || !result.paragraphs.isEmpty()) {
                throw std::runtime_error((name + QStringLiteral(": expected ") + code
                                         + QStringLiteral(", actual ") + result.errorCode).toStdString());
            }
        }
        // libzip 严格目录检查可能在应用层分类之前拒绝这些容器，均不得输出候选。
        for (const auto& name : {QStringLiteral("duplicate.docx"), QStringLiteral("crc.docx"),
                                 QStringLiteral("truncated.docx"), QStringLiteral("encrypted-flag.docx")}) {
            const auto result = inspectDocx(boundaries.filePath(name));
            require(!result.succeeded() && result.paragraphs.isEmpty(), "损坏或歧义容器未被拒绝。");
        }
        const auto assertLimit = [&source](const sceneforge::documents::ZipReadLimits& limits,
                                          const QString& code) {
            const auto result = inspectDocx(source, limits);
            require(result.errorCode == code && result.paragraphs.isEmpty(), "容器限额未生效。");
        };
        sceneforge::documents::ZipReadLimits limits;
        limits.archiveBytes = 16;
        assertLimit(limits, QStringLiteral("archive_limit"));
        limits = {};
        limits.entryBytes = 32;
        assertLimit(limits, QStringLiteral("expanded_size_limit"));
        limits = {};
        limits.totalBytes = 32;
        assertLimit(limits, QStringLiteral("expanded_size_limit"));
        limits = {};
        limits.entries = 1;
        assertLimit(limits, QStringLiteral("entry_count_limit"));
        limits.entries = 0;
        assertLimit(limits, QStringLiteral("invalid_limits"));
        QTemporaryDir directory;
        require(directory.isValid(), "无法创建中文路径目录。");
        const auto unicodePath = QDir(directory.path()).filePath(QStringLiteral("剧本 副本.docx"));
        require(QFile::copy(source, unicodePath), "无法复制路径测试样例。");
        checkRepresentative(inspectDocx(unicodePath));
        require(digest(source) == before, "读取或失败处理改动了原始文件。");
        require(QDir(directory.path()).entryList(QDir::Files).size() == 1,
                "读取过程产生了未声明的解压文件。");
        checkRepresentative(inspectDocx(source));
        std::cout << "DOCX 容器边界、真实 Writer 文件、中文路径和结构校正检查通过。\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
