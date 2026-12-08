#include "../media/sequencemotionrender.h"
#include "../media/sequencerenderrequest.h"
#include "../platform/mediatemporarydirectory.h"
#include "mediaprobebudget.h"
#include <Mlt.h>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <opencv2/core.hpp>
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
    QCoreApplication application(argc, argv);
    QCoreApplication::setLibraryPaths({application.applicationDirPath()});
    const auto fail = [](const QString& text) { return respond({{"formatVersion",1},{"ok",false},{"error",text}},1); };
    try {
        QString error;
        if (!applyMediaProbeBudget(&error)) return fail(error);
        const auto arguments = application.arguments();
        if (arguments.size() != 2 || QFileInfo(arguments.last()).fileName() != "request.json"
            || !sceneforge::platform::isMediaTemporaryFile(arguments.last(), "sequence-motion"))
            return fail(QStringLiteral("需要一份属于当前任务目录的运动分析请求。"));
        QFile requestFile(arguments.last());
        if (!requestFile.open(QIODevice::ReadOnly) || requestFile.size() <= 0 || requestFile.size() > sceneforge::media::maximumSequenceRequestBytes)
            return fail(QStringLiteral("运动分析请求无效或超过上限。"));
        const auto bytes = requestFile.read(sceneforge::media::maximumSequenceRequestBytes + 1); requestFile.close();
        sceneforge::media::SequenceMotionRequest request;
        if (!sceneforge::media::decodeSequenceMotionRequest(bytes, &request, &error)) return fail(error);
        const QDir root(application.applicationDirPath());
        for (const auto* name : {"modules/libmltcore.dll","modules/libmltavformat.dll","data/profiles/atsc_1080p_25",
                 "libopencv_core4120.dll","libopencv_imgproc4120.dll","libopencv_video4120.dll","libopencv_tracking4120.dll"}) {
            const QFileInfo file(root.filePath(name));
            if (!file.isFile() || file.isSymLink() || file.isJunction() || file.canonicalFilePath() != file.absoluteFilePath())
                return fail(QStringLiteral("运动分析组件的固定模块或配置缺失。"));
        }
        qputenv("MLT_REPOSITORY",root.filePath("modules").toUtf8()); qputenv("MLT_DATA",root.filePath("data").toUtf8());
        qputenv("MLT_PROFILES_PATH",root.filePath("data/profiles").toUtf8()); qputenv("MLT_AVFORMAT_THREADS","2"); qputenv("MLT_SLICES_COUNT","4");
        // 仅约束本独立工作进程，不更改主程序或其他媒体任务的全局线程配置。
        static_assert(CV_VERSION_MAJOR == 4 && CV_VERSION_MINOR == 12 && CV_VERSION_REVISION == 0);
        if (cv::getVersionString() != "4.12.0") return fail(QStringLiteral("运动分析运行库与已验证版本不符。"));
        cv::setNumThreads(1);
        if (!mlt_factory_init(root.filePath("modules").toUtf8().constData())) return fail(QStringLiteral("无法初始化运动分析画面引擎。"));
        struct Cleanup { ~Cleanup() { Mlt::Factory::close(); } } cleanup;
        sceneforge::media::SequenceMotionResult result; const auto requestHash = QCryptographicHash::hash(bytes,QCryptographicHash::Sha256);
        if (!sceneforge::media::analyzeSequenceMotion(request,std::make_shared<std::atomic_bool>(false),&result,&error)) return fail(error);
        QByteArray data;
        if (!sceneforge::media::encodeSequenceMotionResult(result,request,requestHash,&data,&error)) return fail(error);
        const auto destination = QFileInfo(arguments.last()).dir().filePath("analysis.json"), staging = destination + ".part";
        if (!sceneforge::platform::isMediaTemporaryFile(destination,"sequence-motion",false) || QFileInfo::exists(destination))
            return fail(QStringLiteral("运动分析结果位置无效或已存在，未覆盖。"));
        QFile file(staging);
        if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly) || file.write(data) != data.size() || !file.flush())
            return fail(QStringLiteral("无法保存运动分析暂存结果。"));
        file.close();
        if (!QFile::rename(staging,destination)) return fail(QStringLiteral("无法发布运动分析结果，既有内容保持。"));
        return respond({{"formatVersion",1},{"ok",true},{"motion",QJsonObject{
            {"requestSha256",QString::fromLatin1(requestHash.toHex())},{"sha256",QString::fromLatin1(QCryptographicHash::hash(data,QCryptographicHash::Sha256).toHex())},
            {"bytes",data.size()},{"frames",result.observations.size()},{"complete",result.complete}}}},0);
    } catch (const std::exception&) { return fail(QStringLiteral("运动分析组件异常，未采用部分结果。")); }
}
