#include "exportdocument.h"
#include "writers/fountainwriter.h"
#include "writers/fdxwriter.h"

#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

int main(int argc, char* argv[])
{
    // 导出使用无窗口平台，所有正文和输出只在父进程创建的私有目录传递。
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    const auto args = app.arguments();
    if (args.size() != 5 || QFileInfo::exists(args[3]) || QFileInfo::exists(args[4])) return 2;
    QFile input(args[2]);
    if (!input.open(QIODevice::ReadOnly) || input.size() > 32 * 1024 * 1024) return 3;
    sceneforge::documents::ExportDocument document;
    QString error;
    const auto object = QJsonDocument::fromJson(input.read(32 * 1024 * 1024)).object();
    if (sceneforge::documents::ExportDocument::fromVariant(object.toVariantMap(), &document, &error)) {
        if (args[1] == QStringLiteral("docx")) sceneforge::documents::writeDocx(document, args[3], &error);
        else if (args[1] == QStringLiteral("pdf")) sceneforge::documents::writePdf(document, args[3], &error);
        else if (args[1] == QStringLiteral("fountain")) sceneforge::documents::writeFountain(document, args[3], &error);
        else if (args[1] == QStringLiteral("fdx")) sceneforge::documents::writeFdx(document, args[3], &error);
        else error = QStringLiteral("不支持的导出格式。");
    }
    QSaveFile report(args[4]);
    const auto bytes = QJsonDocument(QJsonObject{{"version", 1}, {"error", error}}).toJson(QJsonDocument::Compact);
    if (!report.open(QIODevice::WriteOnly) || report.write(bytes) != bytes.size() || !report.commit()) return 4;
    return 0;
}
