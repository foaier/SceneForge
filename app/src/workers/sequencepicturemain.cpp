#include "../media/sequencepicturerender.h"
#include "../media/sequencerenderrequest.h"
#include "../platform/mediatemporarydirectory.h"
#include "mediaprobebudget.h"
#include <Mlt.h>
#include <QGuiApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <cstdio>
#include <exception>

namespace {
int respond(const QJsonObject& result, int status)
{
    QFile output; if (!output.open(stdout, QIODevice::WriteOnly)) return 2;
    const auto bytes = QJsonDocument(result).toJson(QJsonDocument::Compact) + '\n';
    return output.write(bytes) == bytes.size() && output.flush() ? status : 2;
}
}
int main(int argc, char** argv)
{
    // 仅加载系统字体服务，不创建窗口；不继承调用方的 offscreen 测试字体目录。
    qputenv("QT_QPA_PLATFORM", "windows");
    QGuiApplication application(argc, argv);
    // 图片解码插件仅从本组件包加载，避免开发机 Qt 插件掩盖发布包缺失。
    QCoreApplication::setLibraryPaths({application.applicationDirPath()});
    const auto fail = [](const QString& message) { return respond({{"formatVersion", 1}, {"ok", false}, {"error", message}}, 1); };
    try {
        QString error;
        if (!applyMediaProbeBudget(&error)) return fail(error);
        const auto args = application.arguments();
        if (args.size() != 2 || QFileInfo(args.last()).fileName() != "request.json"
            || !sceneforge::platform::isMediaTemporaryFile(args.last(), "sequence-picture"))
            return fail(QStringLiteral("需要一份属于当前任务目录的画面渲染请求。"));
        QFile file(args.last());
        if (!file.open(QIODevice::ReadOnly) || file.size() <= 0 || file.size() > sceneforge::media::maximumSequenceRequestBytes)
            return fail(QStringLiteral("画面渲染请求无效或超出上限。"));
        const auto bytes = file.read(sceneforge::media::maximumSequenceRequestBytes + 1); file.close();
        sceneforge::media::SequencePictureRequest request;
        if (!sceneforge::media::decodeSequencePictureRequest(bytes, &request, &error)) return fail(error);
        const QDir root(application.applicationDirPath());
        for (const auto* name : {"modules/libmltcore.dll", "modules/libmltavformat.dll", "data/profiles/atsc_1080p_25", "imageformats/qjpeg.dll"}) {
            const QFileInfo info(root.filePath(name));
            if (!info.isFile() || info.isSymLink() || info.isJunction() || info.canonicalFilePath() != info.absoluteFilePath())
                return fail(QStringLiteral("画面引擎的固定模块或配置缺失。"));
        }
        // 模块只来自本组件包；不读取机器上其他应用的媒体插件。
        qputenv("MLT_REPOSITORY", root.filePath("modules").toUtf8()); qputenv("MLT_DATA", root.filePath("data").toUtf8());
        qputenv("MLT_PROFILES_PATH", root.filePath("data/profiles").toUtf8());
        qputenv("MLT_AVFORMAT_THREADS", "2"); qputenv("MLT_SLICES_COUNT", "4");
        if (!mlt_factory_init(root.filePath("modules").toUtf8().constData())) return fail(QStringLiteral("无法初始化序列画面引擎。"));
        struct Cleanup { ~Cleanup() { Mlt::Factory::close(); } } cleanup;
        sceneforge::media::SequencePictureReceipt receipt;
        if (!sceneforge::media::writeSequencePicturePreview(request, QFileInfo(args.last()).dir().filePath("frames.rgba64"),
            std::make_shared<std::atomic_bool>(false), &receipt, &error)) return fail(error);
        return respond({{"formatVersion", 1}, {"ok", true}, {"pictures", sceneforge::media::sequencePictureReceiptJson(receipt,
            QCryptographicHash::hash(bytes, QCryptographicHash::Sha256))}}, 0);
    } catch (const std::exception&) { return fail(QStringLiteral("画面引擎意外失败，未采用部分结果。")); }
}
