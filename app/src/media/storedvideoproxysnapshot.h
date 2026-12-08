#pragma once
#include "videoproxyrecord.h"
#include "../platform/mediatemporarydirectory.h"

namespace sceneforge::media {
// 预览借用代理前封存私有副本；登记、磁盘文件及生成组件变化时，拒绝旧会话。
class StoredVideoProxySnapshot final {
public:
    bool prepare(const QString& root, const QString& assetId, const DecodedStreamProbe& source, const QString& worker,
        const std::atomic_bool& cancelled, QString* error, qint64 maximumBytes = 2LL * 1024 * 1024 * 1024);
    bool verify(const std::atomic_bool& cancelled, QString* error) const;
    QString path() const { return m_directory ? m_directory->filePath("proxy.mkv") : QString{}; }
    const VideoProxyRecord& record() const { return m_record; }
private:
    std::unique_ptr<platform::MediaTemporaryDirectory> m_directory;
    QString m_root, m_worker;
    VideoProxyRecord m_record;
};
} // 命名空间 sceneforge::media
