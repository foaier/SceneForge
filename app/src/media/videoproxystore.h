#pragma once
#include "videoproxyrecord.h"
#include <optional>

namespace sceneforge::media {
enum class VideoProxyStoreState { Missing, Registered, Invalid };
struct VideoProxySaveGuard {
    bool enforcePrevious = false;
    std::optional<VideoProxyRecord> previous;
    // 在代理复制核验完成、登记提交之前重新检查原件和任务上下文。
    std::function<bool(QString*)> beforeCommit;
};
// 存储根由调用者固定为作品的可重建代理目录，不接收媒体中的任意相对路径。
VideoProxyStoreState loadVideoProxyRecord(const QString& root, const QString& assetId, int streamIndex,
    VideoProxyRecord* output, QString* error);
bool saveVideoProxy(const QString& root, const VideoProxyRecord& record, const QString& mediaPath,
    const std::atomic_bool& cancelled, QString* error, const VideoProxySaveGuard& guard = {});
bool verifyStoredVideoProxy(const QString& root, const VideoProxyRecord& record,
    const std::atomic_bool& cancelled, QString* error);
bool reconnectVideoProxy(const QString& root, const VideoProxyRecord& expected, const QString& selectedPath,
    const std::atomic_bool& cancelled, QString* error, const std::function<bool(QString*)>& beforeCommit = {});
QString storedVideoProxyPath(const QString& root, const VideoProxyRecord& record);
} // 命名空间 sceneforge::media
