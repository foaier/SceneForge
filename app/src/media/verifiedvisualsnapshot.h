#pragma once
#include "../platform/mediatemporarydirectory.h"
#include <QVariantMap>
#include <atomic>

class QIODevice;
namespace sceneforge::media {
// 视觉资产没有历史文件长度字段；从原件取得长度后，按已登记摘要封存。
// 只负责文件身份和任务副本，实际图片格式与色彩由解码器核验。
class VerifiedVisualSnapshot final {
public:
    VerifiedVisualSnapshot();
    bool prepare(const QString& root, const QVariantMap& asset, qint64 maximumBytes,
        const std::atomic_bool& cancelled, QString* error);
    bool verifyOriginal(const std::atomic_bool& cancelled, QString* error) const;
    QString path() const { return m_path; }
    qint64 fileSize() const { return m_path.isEmpty() ? 0 : m_size; }
private:
    bool copyOrVerify(QIODevice* destination, const std::atomic_bool& cancelled, QString* error) const;
    platform::MediaTemporaryDirectory m_directory;
    QVariantMap m_asset;
    QString m_root, m_path;
    qint64 m_size = 0;
};
} // 命名空间 sceneforge::media
