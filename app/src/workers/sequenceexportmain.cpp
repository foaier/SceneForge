#include "../media/sequenceexportrequest.h"
#include "../media/sequenceexportrender.h"
#include "../platform/mediatemporarydirectory.h"
#include "mediaprobebudget.h"
#include <Mlt.h>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <cstdio>
#include <exception>

namespace {
int respond(const QJsonObject& result, int status)
{
    QFile output;
    if (!output.open(stdout, QIODevice::WriteOnly)) return 2;
    const auto bytes = QJsonDocument(result).toJson(QJsonDocument::Compact) + '\n';
    return output.write(bytes) == bytes.size() && output.flush() ? status : 2;
}
}

int main(int argc, char** argv)
{
    qputenv("QT_QPA_PLATFORM", "windows");
    QGuiApplication application(argc, argv);
    QCoreApplication::setLibraryPaths({application.applicationDirPath()});
    const auto fail = [](const QString& message) {
        return respond({{"formatVersion", 1}, {"ok", false}, {"error", message}}, 1);
    };
    try {
        QString error;
        if (!applyMediaProbeBudget(&error)) return fail(error);
        const auto args = application.arguments();
        if (args.size() != 2 || QFileInfo(args.last()).fileName() != "request.json"
            || !sceneforge::platform::isMediaTemporaryFile(args.last(), "sequence-export"))
            return fail(QStringLiteral("需要一份属于当前任务目录的成片导出请求。"));
        QFile file(args.last());
        if (!file.open(QIODevice::ReadOnly) || file.size() <= 0
            || file.size() > sceneforge::media::maximumSequenceExportRequestBytes)
            return fail(QStringLiteral("成片导出请求无效或超出上限。"));
        const auto bytes = file.read(sceneforge::media::maximumSequenceExportRequestBytes + 1);
        file.close();
        sceneforge::media::SequenceExportRequest request;
        if (!sceneforge::media::decodeSequenceExportRequest(bytes, &request, &error)) return fail(error);

        const QDir root(application.applicationDirPath());
        for (const auto* name : {"modules/libmltcore.dll", "modules/libmltavformat.dll", "data/profiles/atsc_1080p_25",
                 "imageformats/qjpeg.dll", "avcodec-62.dll", "avformat-62.dll", "avutil-60.dll", "swscale-9.dll", "swresample-6.dll"}) {
            const QFileInfo info(root.filePath(name));
            if (!info.isFile() || info.isSymLink() || info.isJunction() || info.canonicalFilePath() != info.absoluteFilePath())
                return fail(QStringLiteral("成片编码组件的固定模块、运行库或配置缺失。"));
        }
        qputenv("MLT_REPOSITORY", root.filePath("modules").toUtf8());
        qputenv("MLT_DATA", root.filePath("data").toUtf8());
        qputenv("MLT_PROFILES_PATH", root.filePath("data/profiles").toUtf8());
        qputenv("MLT_AVFORMAT_THREADS", "2"); qputenv("MLT_SLICES_COUNT", "4");
        if (!mlt_factory_init(root.filePath("modules").toUtf8().constData()))
            return fail(QStringLiteral("无法初始化隔离的成片媒体引擎。"));
        struct Cleanup { ~Cleanup() { Mlt::Factory::close(); } } cleanup;
        QJsonObject receipt;
        const auto taskDirectory = QFileInfo(args.last()).absolutePath();
        std::atomic_bool cancelled{false};
        if (!sceneforge::media::renderSequenceExport(request, bytes, taskDirectory,
            cancelled, &receipt, &error)) return fail(error);
        return respond({{"formatVersion", 1}, {"ok", true}, {"receipt", receipt}}, 0);
    } catch (const std::exception&) {
        return fail(QStringLiteral("成片导出组件异常，未采用部分输出。"));
    }
}
