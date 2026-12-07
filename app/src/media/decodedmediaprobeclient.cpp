#include "decodedmediaprobeclient.h"
#include "mediaworkerclient.h"
#include "../platform/mediatemporarydirectory.h"
#include <QCoreApplication>
#include <QDir>

namespace sceneforge::media {
QString defaultMediaProbeWorker()
{ return QDir(QCoreApplication::applicationDirPath()).filePath("media-probe/SceneForgeMediaProbeWorker.exe"); }
bool probeMediaInWorker(const QString& workerPath, const DecodedProbeRequest& request,
    const std::atomic_bool& cancelled, DecodedStreamProbe* output, QString* error)
{
    if (error) error->clear();
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    if (!output) return fail(QStringLiteral("缺少媒体探测输出。"));
    if (cancelled.load()) return fail(QStringLiteral("媒体探测已取消。"));
    platform::MediaTemporaryDirectory directory("media-probe");
    if (!directory.isValid()) return fail(QStringLiteral("无法创建媒体探测任务目录。"));
    const auto path = directory.filePath("request.json");
    if (!writeMediaWorkerRequest(path, mediaWorkerRequest(request), error)) return false;
    QJsonObject object;
    if (!runMediaWorker(workerPath, path, {}, request.timeoutMilliseconds, cancelled, &object, error)) return false;
    DecodedStreamProbe probe;
    if (!readDecodedProbe(object["probe"].toObject(), &probe, error)) return false;
    if (probe.sha256 != request.sha256 || probe.fileSize != request.fileSize || probe.streamIndex != request.streamIndex)
        return fail(QStringLiteral("媒体探测回执不属于本次选定原件与流。"));
    *output = std::move(probe); return true;
}
} // 命名空间 sceneforge::media
