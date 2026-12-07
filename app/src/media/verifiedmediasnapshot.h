#pragma once
#include "../project/projectdraft.h"
#include "../platform/mediatemporarydirectory.h"
#include <atomic>
class QFile;

namespace sceneforge::media {
class VerifiedMediaSnapshot final {
public:
    VerifiedMediaSnapshot();
    bool prepare(const QString& root, const project::MediaAssetDraft& asset, qint64 maximumBytes,
                 const std::atomic_bool& cancelled, QString* error);
    bool verifyOriginal(const std::atomic_bool& cancelled, QString* error) const;
    QString path() const;
private:
    bool copyOrVerify(QFile* destination, const std::atomic_bool& cancelled, QString* error) const;
    platform::MediaTemporaryDirectory m_directory;
    QString m_root;
    QString m_snapshot;
    project::MediaAssetDraft m_asset;
};
} // 命名空间 sceneforge::media
