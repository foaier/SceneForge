#include "docxreader.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <iostream>

int main(int argc, char* argv[])
{
    QCoreApplication application(argc, argv);
    const auto arguments = application.arguments();
    if (arguments.size() != 2) {
        std::cerr << "用法: SceneForgeDocxProbe <DOCX 文件>\n";
        return 2;
    }
    const auto result = sceneforge::documents::inspectDocx(arguments.at(1));
    int tableParagraphs = 0;
    int insertedRuns = 0;
    int deletedRuns = 0;
    for (const auto& paragraph : result.paragraphs) {
        tableParagraphs += paragraph.inTable ? 1 : 0;
        for (const auto& run : paragraph.runs) {
            insertedRuns += run.kind == QStringLiteral("inserted") ? 1 : 0;
            deletedRuns += run.kind == QStringLiteral("deleted") ? 1 : 0;
        }
    }
    // 只输出诊断计数与校正类别，正文不进入终端日志。
    const QJsonObject report{
        {QStringLiteral("success"), result.succeeded()},
        {QStringLiteral("errorCode"), result.errorCode},
        {QStringLiteral("mainPart"), result.mainPart},
        {QStringLiteral("parts"), result.partCount},
        {QStringLiteral("paragraphs"), result.paragraphs.size()},
        {QStringLiteral("tableParagraphs"), tableParagraphs},
        {QStringLiteral("insertedRuns"), insertedRuns},
        {QStringLiteral("deletedRuns"), deletedRuns},
        {QStringLiteral("warnings"), QJsonArray::fromStringList(result.warnings)}
    };
    std::cout << QJsonDocument(report).toJson().constData();
    return result.succeeded() ? 0 : 1;
}
