#include "mediaworkerclient.h"
#include "../platform/mediaworkerprocessguard.h"
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QProcess>

namespace sceneforge::media {
QProcessEnvironment isolatedMediaWorkerEnvironment(const QString& workerPath)
{
    QProcessEnvironment result;
    const auto inherited = QProcessEnvironment::systemEnvironment();
    for (const auto* name : {"SystemRoot", "WINDIR", "TEMP", "TMP"})
        if (inherited.contains(name)) result.insert(name, inherited.value(name));
    const QDir system(inherited.value("SystemRoot"));
    result.insert("PATH", QDir::toNativeSeparators(QFileInfo(workerPath).absolutePath()) + QDir::listSeparator()
        + QDir::toNativeSeparators(system.filePath("System32")) + QDir::listSeparator() + system.absolutePath());
    return result;
}
QJsonObject mediaWorkerRequest(const DecodedProbeRequest& request)
{
    return {{"formatVersion", 1}, {"path", request.path}, {"sha256", request.sha256}, {"fileSize", request.fileSize},
        {"streamIndex", request.streamIndex}, {"timeoutMilliseconds", request.timeoutMilliseconds},
        {"trimAudioPadding", request.trimAudioPadding}};
}
bool writeMediaWorkerRequest(const QString& path, const QJsonObject& request, QString* error)
{
    const auto bytes = QJsonDocument(request).toJson(QJsonDocument::Compact);
    QFile file(path);
    if (bytes.size() > 16384 || !file.open(QIODevice::WriteOnly | QIODevice::NewOnly)
        || file.write(bytes) != bytes.size() || !file.flush()) {
        if (error) *error = QStringLiteral("媒体任务请求写入失败。");
        return false;
    }
    return true;
}
bool runMediaWorker(const QString& workerPath, const QString& requestPath, const QStringList& options,
    int timeoutMilliseconds, const std::atomic_bool& cancelled, QJsonObject* output, QString* error,
    const QProcessEnvironment* environment)
{
    if (error) error->clear();
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    if (!output || timeoutMilliseconds <= 0 || timeoutMilliseconds > maximumMediaWorkerTimeoutMilliseconds)
        return fail(QStringLiteral("媒体任务的输出或期限无效。"));
    if (cancelled.load()) return fail(QStringLiteral("媒体任务已取消。"));
    const QFileInfo worker(workerPath);
    if (!worker.isAbsolute() || !worker.isFile() || worker.isSymLink() || worker.isJunction())
        return fail(QStringLiteral("本机媒体任务组件不可用，请检查安装；原件保持不变。"));
    if (worker.fileName().compare("SceneForgeMediaProbeWorker.exe", Qt::CaseInsensitive) == 0) {
        for (const auto* library : {"avcodec-62.dll", "avformat-62.dll", "avutil-60.dll", "swresample-6.dll", "swscale-9.dll"}) {
            const QFileInfo dependency(worker.dir().filePath(library));
            if (!dependency.isFile() || dependency.isSymLink() || dependency.isJunction())
                return fail(QStringLiteral("本机媒体任务组件缺少运行库，请检查安装；原件保持不变。"));
        }
    }
    const bool picture = worker.fileName().compare("SceneForgePictureWorker.exe", Qt::CaseInsensitive) == 0;
    const bool motion = worker.fileName().compare("SceneForgeMotionWorker.exe", Qt::CaseInsensitive) == 0;
    if (picture || motion || worker.fileName().compare("SceneForgeSequenceWorker.exe", Qt::CaseInsensitive) == 0) {
        for (const auto* library : {"libmlt-7.dll", "libmlt++-7.dll", "Qt6Core.dll", "libgcc_s_seh-1.dll",
                 "libstdc++-6.dll", "libwinpthread-1.dll", "modules/libmltcore.dll", "data/profiles/atsc_1080p_25"}) {
            const QFileInfo dependency(worker.dir().filePath(library));
            if (!dependency.isFile() || dependency.isSymLink() || dependency.isJunction()
                || dependency.absoluteFilePath() != dependency.canonicalFilePath())
                return fail(QStringLiteral("本机序列渲染组件缺少运行库或配置，请检查安装；原件保持不变。"));
        }
    }
    if (picture || motion) {
        for (const auto* library : {"modules/libmltavformat.dll", "avfilter-11.dll", "avcodec-62.dll", "avformat-62.dll", "avutil-60.dll", "swscale-9.dll", "swresample-6.dll"}) {
            const QFileInfo dependency(worker.dir().filePath(library));
            if (!dependency.isFile() || dependency.isSymLink() || dependency.isJunction()
                || dependency.absoluteFilePath() != dependency.canonicalFilePath())
                return fail(QStringLiteral("本机画面渲染组件缺少运行库，请检查安装。"));
        }
    }
    if (motion) {
        for (const auto* library : {"libopencv_core4120.dll", "libopencv_imgproc4120.dll", "libopencv_video4120.dll", "libopencv_tracking4120.dll"}) {
            const QFileInfo dependency(worker.dir().filePath(library));
            if (!dependency.isFile() || dependency.isSymLink() || dependency.isJunction()
                || dependency.absoluteFilePath() != dependency.canonicalFilePath())
                return fail(QStringLiteral("本机运动分析组件缺少固定运行库，请检查安装。"));
        }
    }
    platform::MediaWorkerProcessGuard lifetime;
    QProcess child; child.setWorkingDirectory(QFileInfo(requestPath).absolutePath());
    if (environment) child.setProcessEnvironment(*environment);
    if (!lifetime.prepare(&child, error)) return false;
    // 没有 shell、继承的输入流或媒体文件地址拼接。
    QElapsedTimer timer; timer.start(); child.start(worker.absoluteFilePath(), options + QStringList{requestPath}); child.closeWriteChannel();
    const auto stop = [&](const QString& message) {
        if (child.state() != QProcess::NotRunning) { child.kill(); child.waitForFinished(5000); }
        return fail(message);
    };
    QByteArray response; qint64 stderrBytes = 0;
    // 流清单最多包含 256 条记录；仅此已知操作使用较大的有界回执。
    const qsizetype responseLimit = options == QStringList{"--inspect-streams"} ? 262144 : 32768;
    while (child.state() != QProcess::NotRunning) {
        if (cancelled.load()) return stop(QStringLiteral("媒体任务已取消，未保留部分结果。"));
        if (timer.elapsed() >= timeoutMilliseconds) return stop(QStringLiteral("媒体任务超时，未保留部分结果。"));
        child.waitForFinished(25);
        response += child.readAllStandardOutput(); stderrBytes += child.readAllStandardError().size();
        if (response.size() > responseLimit || stderrBytes > 65536) return stop(QStringLiteral("媒体任务响应超出资源上限。"));
    }
    response += child.readAllStandardOutput(); stderrBytes += child.readAllStandardError().size();
    if (cancelled.load()) return fail(QStringLiteral("媒体任务已取消，未采用返回结果。"));
    if (timer.elapsed() >= timeoutMilliseconds) return fail(QStringLiteral("媒体任务超时，未采用返回结果。"));
    if (child.error() == QProcess::FailedToStart || child.exitStatus() != QProcess::NormalExit)
        return fail(QStringLiteral("媒体任务组件无法启动或意外退出；可检查安装后重试。"));
    if (response.size() > responseLimit || stderrBytes > 65536) return fail(QStringLiteral("媒体任务响应超出资源上限。"));
    QJsonParseError parse; const auto document = QJsonDocument::fromJson(response, &parse);
    if (parse.error != QJsonParseError::NoError || !document.isObject()) return fail(QStringLiteral("媒体任务没有返回有效回执。"));
    const auto object = document.object();
    if (object.size() != 3 || object["formatVersion"] != QJsonValue(1) || !object["ok"].isBool())
        return fail(QStringLiteral("媒体任务回执的格式无效。"));
    if (!object["ok"].toBool()) {
        const auto message = object["error"].toString();
        return fail(child.exitCode() == 1 && !message.isEmpty() && message.size() <= 4096
            ? message : QStringLiteral("媒体任务失败回执不完整。"));
    }
    if (child.exitCode() != 0) return fail(QStringLiteral("媒体工作进程退出状态与回执不一致。"));
    *output = object; return true;
}
} // 命名空间 sceneforge::media
