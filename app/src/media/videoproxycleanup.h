#pragma once
#include "videoproxyrecord.h"
#include <QVector>

namespace sceneforge::media {
struct VideoProxyCleanupEntry {
    VideoProxyRecord record;
    bool payloadPresent = false;
};
struct VideoProxyCleanupPlan {
    QString root, catalogDigest;
    QVector<VideoProxyCleanupEntry> entries;
    qint64 bytes = 0;
    int retainedFiles = 0;
};
struct VideoProxyCleanupResult {
    qint64 removedBytes = 0;
    int removedFiles = 0;
};
// 只列出有有效归属回执、字节一致且未被任何当前登记引用的副本。
bool inspectVideoProxyCleanup(const QString& root, const std::atomic_bool& cancelled,
    VideoProxyCleanupPlan* output, QString* error);
// 执行时持有与生成相同的目录锁并复核方案；取消/失败可保留已完成的缓存清理。
bool cleanVideoProxies(const VideoProxyCleanupPlan& reviewed, const std::atomic_bool& cancelled,
    VideoProxyCleanupResult* output, QString* error);
} // 命名空间 sceneforge::media
