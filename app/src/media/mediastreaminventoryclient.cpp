#include "mediastreaminventory.h"
#include "mediaworkerclient.h"
#include "../platform/mediatemporarydirectory.h"

namespace sceneforge::media {
bool inspectMediaStreamsInWorker(const QString& workerPath, const DecodedProbeRequest& request,
    const std::atomic_bool& cancelled, MediaStreamInventory* output, QString* error)
{
    if (error) error->clear();
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    if (!output || cancelled.load()) return fail(QStringLiteral("媒体流检查缺少输出或已取消。"));
    // 流清单与完整解码共用探测请求目录，只写入可清理的 request.json。
    platform::MediaTemporaryDirectory directory("media-probe");
    if (!directory.isValid()) return fail(QStringLiteral("无法创建媒体流检查目录。"));
    const auto path = directory.filePath("request.json");
    if (!writeMediaWorkerRequest(path, mediaWorkerRequest(request), error)) return false;
    QJsonObject object;
    if (!runMediaWorker(workerPath, path, {"--inspect-streams"}, request.timeoutMilliseconds, cancelled, &object, error)) return false;
    MediaStreamInventory result;
    if (!readMediaStreamInventory(object["inventory"].toObject(), &result, error)) return false;
    if (result.sha256 != request.sha256 || result.fileSize != request.fileSize)
        return fail(QStringLiteral("媒体流清单不属于本次选定原件。"));
    *output = std::move(result); return true;
}
} // 命名空间 sceneforge::media
