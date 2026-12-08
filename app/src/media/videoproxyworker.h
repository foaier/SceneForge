#pragma once
#include "videoproxyrecord.h"
#include "../platform/mediatemporarydirectory.h"

namespace sceneforge::media {
// 实际生成程序和 FFmpeg 动态库的字节身份；不使用版本标签代替文件核验。
QString videoProxyGeneratorDigest(const QString& worker, const std::atomic_bool& cancelled, QString* error);
// 独占生成任务目录直到使用方完成登记；取消、失败或析构只清理本任务拥有的文件。
class GeneratedVideoProxy final {
public:
    bool prepare(const QString& worker, const DecodedProbeRequest& request, const DecodedStreamProbe& source,
        int maximumDimension, const QString& generatorDigest, const std::atomic_bool& cancelled, QString* error);
    QString path() const { return m_directory ? m_directory->filePath("proxy.mkv") : QString{}; }
    const DecodedStreamProbe& probe() const { return m_proxy; }
private:
    std::unique_ptr<platform::MediaTemporaryDirectory> m_directory;
    DecodedStreamProbe m_proxy;
};
} // 命名空间 sceneforge::media
