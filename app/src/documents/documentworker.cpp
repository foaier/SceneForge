#include "readers/docxreader.h"
#include "readers/pdftextreader.h"
#include "readers/fountainreader.h"
#include "readers/fdxreader.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

// 每次读取在独立进程内串行执行。正文只写入私有临时结果文件，不进入日志或标准输出。
int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    if (args.size() != 4 || QFileInfo(args[2]).canonicalFilePath().isEmpty()
        || QFileInfo::exists(args[3])) {
        return 2;
    }
    using namespace sceneforge::documents;
    QJsonArray blocks;
    QJsonArray warnings;
    QString error;
    if (args[1] == QStringLiteral("fdx")) {
        const auto result = readFdx(args[2]);
        error = result.errorCode;
        warnings = QJsonArray::fromStringList(result.warnings);
        blocks = QJsonArray::fromVariantList(result.blocks);
    } else if (args[1] == QStringLiteral("fountain")) {
        const auto result = readFountain(args[2]);
        error = result.errorCode;
        warnings = QJsonArray::fromStringList(result.warnings);
        blocks = QJsonArray::fromVariantList(result.blocks);
    } else if (args[1] == QStringLiteral("docx")) {
        const auto result = inspectDocx(args[2]);
        error = result.errorCode;
        warnings = QJsonArray::fromStringList(result.warnings);
        int paragraphNumber = 0;
        for (const auto& paragraph : result.paragraphs) {
            if (blocks.size() >= 5000) { error = QStringLiteral("preview_limit"); break; }
            QJsonArray runs;
            QString original;
            bool special = false;
            for (const auto& run : paragraph.runs) {
                runs.append(QJsonObject{{"text", run.text}, {"kind", run.kind}});
                if (run.kind != QStringLiteral("normal")) {
                    special = true;
                    const QString label = run.kind == QStringLiteral("inserted") ? QStringLiteral("插入修订")
                        : run.kind == QStringLiteral("deleted") ? QStringLiteral("删除修订")
                        : QStringLiteral("字段指令，未执行");
                    original += QStringLiteral("【%1：%2】").arg(label, run.text);
                } else {
                    original += run.text;
                }
            }
            blocks.append(QJsonObject{{"original", original}, {"text", original},
                {"location", QStringLiteral("第 %1 段%2").arg(++paragraphNumber)
                    .arg(paragraph.inTable ? QStringLiteral("（表格内）") : QString())},
                {"style", paragraph.styleId}, {"runs", runs}, {"special", special}});
        }
    } else if (args[1] == QStringLiteral("pdf")) {
        const auto result = readPdfText(args[2]);
        error = result.errorCode;
        warnings.append(QStringLiteral("pdf_reading_order"));
        for (const auto& page : result.pages) {
            if (blocks.size() >= 5000) { error = QStringLiteral("preview_limit"); break; }
            if (page.text.trimmed().isEmpty()) {
                blocks.append(QJsonObject{{"original", ""}, {"text", ""},
                    {"location", QStringLiteral("第 %1 页：未提取到文字，需人工整理").arg(page.number)},
                    {"special", true}});
                warnings.append(QStringLiteral("pdf_no_text"));
                continue;
            }
            if (page.unmappedCharacters > 0) {
                warnings.append(QStringLiteral("pdf_unmapped_characters"));
            }
            auto lines = page.text;
            lines.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
            lines.replace(QLatin1Char('\r'), QLatin1Char('\n'));
            int lineNumber = 0;
            for (const auto& line : lines.split(QLatin1Char('\n'))) {
                if (blocks.size() >= 5000) { error = QStringLiteral("preview_limit"); break; }
                blocks.append(QJsonObject{{"original", line}, {"text", line},
                    {"location", QStringLiteral("第 %1 页，第 %2 行").arg(page.number).arg(++lineNumber)},
                    {"special", page.unmappedCharacters > 0}});
            }
            if (!error.isEmpty()) break;
        }
    } else {
        return 2;
    }
    // 限额失败不发布部分识别结果，也不把超大结果交给界面逐段展示。
    if (blocks.size() > 5000) {
        error = QStringLiteral("preview_limit");
    }
    if (!error.isEmpty()) {
        blocks = {};
        warnings = {};
    }
    const auto bytes = QJsonDocument(QJsonObject{{"version", 1}, {"format", args[1]},
        {"error", error}, {"warnings", warnings}, {"blocks", blocks}}).toJson(QJsonDocument::Compact);
    if (bytes.size() > 32 * 1024 * 1024) {
        return 3;
    }
    QSaveFile output(args[3]);
    if (!output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size() || !output.commit()) {
        return 4;
    }
    return 0;
}
