#include "../../src/documents/exportdocument.h"
#include "../../src/documents/readers/docxreader.h"
#include "../../src/documents/readers/pdftextreader.h"

#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QTemporaryDir>
#include <QJsonDocument>

#include <iostream>
#include <stdexcept>

using namespace sceneforge::documents;
namespace {
void require(bool condition, const QString& message)
{
    if (!condition) throw std::runtime_error(message.toStdString());
}
QByteArray bytes(const QString& path)
{
    QFile file(path);
    require(file.open(QIODevice::ReadOnly), QStringLiteral("无法读取验证文件。"));
    return file.readAll();
}
}

int main(int argc, char* argv[])
{
    QGuiApplication app(argc, argv);
    try {
        require(app.arguments().size() == 2, QStringLiteral("需要样例输出目录。"));
        // 每轮验证创建独立目录，不能覆盖已有样例或用户文件。
        require(QDir().mkpath(app.arguments()[1]), QStringLiteral("无法创建样例根目录。"));
        QTemporaryDir samples(QDir(app.arguments()[1]).filePath(QStringLiteral("run-XXXXXX")));
        require(samples.isValid(), QStringLiteral("无法创建独立样例目录。"));
        samples.setAutoRemove(false);
        for (const auto& templateId : {QStringLiteral("short_drama"), QStringLiteral("screenplay"), QStringLiteral("plain")}) {
            ExportDocument document;
            document.title = QStringLiteral("末卷 The Last Reel");
            document.author = QStringLiteral("测试作者 Author");
            document.templateId = templateId;
            document.paragraphs = {{"title", document.title}, {"meta", document.author},
                {"episode", QStringLiteral("第一集 / Episode One")}, {"scene_heading", QStringLiteral("场 1 · 内景 放映室 夜")},
                {"action", QStringLiteral("原样保留 <标签> & 引号 \"text\"。")},
                {"character", QStringLiteral("林舟 MAYA")}, {"parenthetical", QStringLiteral("（压低声音）")}};
            for (int i = 0; i < 200; ++i) document.paragraphs.append({"dialogue",
                QStringLiteral("Anchor_%1 这卷胶片记录了十年前的故事。We watch the last reel together.").arg(i, 3, 10, QLatin1Char('0'))});
            document.paragraphs.append({"episode", QStringLiteral("第二集 / Episode Two"), true});
            document.paragraphs.append({"dialogue", QStringLiteral("LastAnchor 最后一页的对白\n第二行仍需保留。")});
            const auto pdf = samples.filePath(templateId + QStringLiteral(".pdf"));
            const auto docx = samples.filePath(templateId + QStringLiteral(".docx"));
            ExportDocument validated;
            QString error;
            require(ExportDocument::fromVariant(document.toVariant(), &validated, &error), error);
            require(writeDocx(validated, docx, &error), error);
            require(writePdf(validated, pdf, &error), error);
            const auto docxResult = inspectDocx(docx);
            require(docxResult.succeeded(), QStringLiteral("DOCX 自身读取失败：") + docxResult.errorCode);
            require(docxResult.paragraphs.size() == document.paragraphs.size(), QStringLiteral("DOCX 段落数量不一致。"));
            for (int index = 0; index < document.paragraphs.size(); ++index) {
                QString text;
                for (const auto& run : docxResult.paragraphs[index].runs) text += run.text;
                require(text == document.paragraphs[index].text, QStringLiteral("DOCX 文字往返发生损失。"));
                require(docxResult.paragraphs[index].styleId == QStringLiteral("SF_") + document.paragraphs[index].kind,
                    QStringLiteral("DOCX 语义样式未保留。"));
            }
            const auto pdfResult = readPdfText(pdf);
            require(pdfResult.succeeded() && pdfResult.pages.size() > 2, QStringLiteral("PDF 未生成可提取的多页文本。"));
            QString text;
            for (const auto& page : pdfResult.pages) text += page.text;
            require(text.contains(QStringLiteral("林舟")) && text.contains(QStringLiteral("LastAnchor"))
                && text.contains(QStringLiteral("第二行仍需保留")) && text.contains(QStringLiteral("<标签> &")),
                QStringLiteral("PDF 中文、转义文字或末页文字丢失。"));
            qsizetype previous = -1;
            for (int i = 0; i < 200; ++i) {
                const auto anchor = QStringLiteral("Anchor_%1").arg(i, 3, 10, QLatin1Char('0'));
                const auto position = text.indexOf(anchor);
                require(position > previous && text.count(anchor) == 1, QStringLiteral("PDF 跨页正文丢失、重复或乱序：") + anchor);
                previous = position;
            }
            const auto originalPdf = bytes(pdf);
            const auto originalDocx = bytes(docx);
            require(!writePdf(validated, pdf, &error) && !writeDocx(validated, docx, &error)
                && bytes(pdf) == originalPdf && bytes(docx) == originalDocx, QStringLiteral("覆盖了已有输出。"));
            std::cout << templateId.toStdString() << ": " << pdfResult.pages.size() << " pages, "
                << docxResult.paragraphs.size() << " paragraphs\n";
        }
        ExportDocument invalid;
        QString error;
        require(!ExportDocument::fromVariant({{"version", 1}, {"template", "unknown"}}, &invalid, &error),
                QStringLiteral("接受了无效快照。"));
        std::cout << "样例目录：" << samples.path().toStdString() << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
