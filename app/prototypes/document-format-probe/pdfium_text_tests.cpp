#include "pdftextreader.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QProcess>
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
    require(file.open(QIODevice::ReadOnly), "无法读取样例摘要。");
    return QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256);
}

void expectError(const QString& path, const QString& code,
                 const sceneforge::documents::PdfReadLimits& limits = {})
{
    const auto result = sceneforge::documents::readPdfText(path, limits);
    require(!result.succeeded() && result.errorCode == code && result.pages.isEmpty(),
            "错误类别不匹配，或失败时暴露了部分结果。");
}

} // 匿名命名空间

int main(int argc, char* argv[])
{
    QCoreApplication application(argc, argv);
    const auto arguments = application.arguments();
    if (arguments.size() != 4) {
        std::cerr << "用法: SceneForgePdfiumTextTests <基础样例目录> <边界样例目录> <原型可执行文件>\n";
        return 2;
    }
    try {
        using sceneforge::documents::readPdfText;
        const QDir fixtures(arguments.at(1));
        const QDir boundaries(arguments.at(2));
        const auto source = fixtures.filePath(QStringLiteral("text-layer.pdf"));
        const auto originalHash = digest(source);
        const auto text = readPdfText(source);
        require(text.succeeded() && text.status == QStringLiteral("text") && text.pages.size() == 1,
                "文本层 PDF 没有返回一页可校正文本。");
        require(text.pages.first().text.contains(QStringLiteral("INT. OLD THEATRE - NIGHT"))
                    && text.pages.first().text.contains(QStringLiteral("The last reel is still here."))
                    && text.pages.first().text.contains(QStringLiteral("Then we watch it together.")),
                "场景、对白或第二栏文本丢失。");
        require(digest(source) == originalHash, "读取修改了源 PDF。");

        const auto office = readPdfText(fixtures.filePath(QStringLiteral("libreoffice-writer.pdf")));
        require(office.succeeded() && office.status == QStringLiteral("text") && office.pages.size() == 2
                    && office.pages.at(0).text.contains(QStringLiteral("玛雅找到最后一卷胶片。"))
                    && office.pages.at(0).text.contains(QStringLiteral("The last reel is still here."))
                    && office.pages.at(1).text.contains(QStringLiteral("INT. PROJECTION ROOM")),
                "LibreOffice 两页样例的中文、对白或页序丢失。");

        for (const auto& name : {QStringLiteral("scan-image-only.pdf"), QStringLiteral("text-drawn.pdf")}) {
            const auto result = readPdfText(fixtures.filePath(name));
            require(result.succeeded() && result.status == QStringLiteral("no_text")
                        && result.pages.size() == 1 && result.pages.first().text.isEmpty(),
                    "无可提取文本样例被误报为已识别文本。");
        }
        const auto mixed = readPdfText(boundaries.filePath(QStringLiteral("mixed.pdf")));
        require(mixed.succeeded() && mixed.status == QStringLiteral("mixed_text")
                    && mixed.pages.size() == 2 && mixed.pages.at(0).number == 1
                    && mixed.pages.at(1).number == 2 && mixed.pages.at(1).text.isEmpty(),
                "混合 PDF 没有保留第二页的人工整理边界。");

        const auto unicode = readPdfText(boundaries.filePath(QStringLiteral("unicode.pdf")));
        require(unicode.succeeded() && unicode.status == QStringLiteral("text")
                    && unicode.pages.first().text.contains(QString::fromUcs4(U"镜造\U00020000")),
                "中文或补充平面字符未保留。");
        const auto unmapped = readPdfText(boundaries.filePath(QStringLiteral("unmapped.pdf")));
        require(unmapped.succeeded() && unmapped.status == QStringLiteral("partial_text")
                    && unmapped.pages.first().unmappedCharacters == 1
                    && unmapped.pages.first().text.contains(QChar::ReplacementCharacter),
                "不可映射字符被静默丢弃。");

        QTemporaryDir unicodePath;
        require(unicodePath.isValid(), "无法创建中文路径测试目录。");
        const auto relocated = QDir(unicodePath.path()).filePath(QStringLiteral("剧本 副本.pdf"));
        require(QFile::copy(source, relocated), "无法建立中文路径样例。");
        const auto relocatedResult = readPdfText(relocated);
        require(relocatedResult.succeeded() && relocatedResult.pages.size() == 1
                    && relocatedResult.pages.first().text == text.pages.first().text,
                "中文路径文本读取不一致。");
        QProcess overwrite;
        overwrite.start(arguments.at(3), {relocated, relocated});
        require(overwrite.waitForFinished(10000) && overwrite.exitStatus() == QProcess::NormalExit
                    && overwrite.exitCode() == 2 && digest(relocated) == originalHash,
                "原型报告覆盖了输入 PDF，或未明确拒绝同一路径。");

        for (const auto& name : {QStringLiteral("truncated.pdf"), QStringLiteral("not-pdf.pdf"),
                                 QStringLiteral("empty.pdf"), QStringLiteral("no-pages.pdf")}) {
            expectError(boundaries.filePath(name), QStringLiteral("invalid_document"));
        }
        expectError(boundaries.filePath(QStringLiteral("missing.pdf")), QStringLiteral("io"));
        expectError(boundaries.filePath(QStringLiteral("encrypted.pdf")), QStringLiteral("encrypted"));
        expectError(boundaries.filePath(QStringLiteral("owner-protected.pdf")), QStringLiteral("encrypted"));

        sceneforge::documents::PdfReadLimits limits;
        limits.fileBytes = 16;
        expectError(source, QStringLiteral("file_limit"), limits);
        limits = {};
        limits.pages = 1;
        expectError(boundaries.filePath(QStringLiteral("two-pages.pdf")), QStringLiteral("page_limit"), limits);
        limits = {};
        limits.charactersPerPage = 10;
        expectError(source, QStringLiteral("text_limit"), limits);
        limits = {};
        limits.totalCharacters = static_cast<int>(text.pages.first().text.toUcs4().size());
        expectError(boundaries.filePath(QStringLiteral("two-pages.pdf")), QStringLiteral("text_limit"), limits);
        limits = {};
        limits.pages = 0;
        expectError(source, QStringLiteral("invalid_limits"), limits);

        // 失败后重复读取同一原件，核对句柄释放和库生命周期。
        const auto reread = readPdfText(source);
        require(reread.succeeded() && reread.pages.size() == 1
                    && reread.pages.first().text == text.pages.first().text
                    && digest(source) == originalHash,
                "失败后重读失败或源文件被修改。");
        std::cout << "PDFium 原生文本、Unicode、混合页、加密、损坏、限额及源文件保护检查通过。\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
