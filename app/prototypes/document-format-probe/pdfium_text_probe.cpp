#include "pdftextreader.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

#include <iostream>

int main(int argc, char* argv[])
{
    QCoreApplication application(argc, argv);
    const QStringList arguments = application.arguments();
    if (arguments.size() < 2 || arguments.size() > 3) {
        std::cerr << "用法: SceneForgePdfiumTextProbe <PDF> [文本报告输出路径]\n";
        return 2;
    }
    if (arguments.size() == 3) {
        const QString input = QFileInfo(arguments.at(1)).canonicalFilePath();
        const QString output = QFileInfo(arguments.at(2)).canonicalFilePath();
        // 包括相对路径和符号链接别名，禁止报告覆盖输入原件。
#ifdef Q_OS_WIN
        const auto sensitivity = Qt::CaseInsensitive;
#else
        const auto sensitivity = Qt::CaseSensitive;
#endif
        if (!input.isEmpty() && input.compare(output, sensitivity) == 0) {
            std::cerr << "报告路径不能是输入 PDF。\n";
            return 2;
        }
    }
    const auto result = sceneforge::documents::readPdfText(arguments.at(1));
    QJsonArray summaryPages;
    QJsonArray contentPages;
    for (const auto& page : result.pages) {
        QJsonObject summary{{QStringLiteral("number"), page.number},
                            {QStringLiteral("utf16Units"), page.text.size()},
                            {QStringLiteral("unicodeScalars"), page.text.toUcs4().size()},
                            {QStringLiteral("unmappedCharacters"), page.unmappedCharacters}};
        summaryPages.append(summary);
        summary.insert(QStringLiteral("text"), page.text);
        contentPages.append(summary);
    }
    QJsonObject report{{QStringLiteral("status"), result.status},
                       {QStringLiteral("errorCode"), result.errorCode},
                       {QStringLiteral("message"), result.message},
                       {QStringLiteral("pages"), summaryPages}};
    // 正文仅在显式指定的报告文件中输出，终端只显示页数和状态。
    std::cout << QJsonDocument(report).toJson().constData();
    if (arguments.size() == 3) {
        QSaveFile output(arguments.at(2));
        report.insert(QStringLiteral("pages"), contentPages);
        const auto bytes = QJsonDocument(report).toJson();
        if (!output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size()
            || !output.commit()) {
            std::cerr << "无法保存原型文本报告。\n";
            return 1;
        }
    }
    return result.succeeded() ? 0 : 1;
}
