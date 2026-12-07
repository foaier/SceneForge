#include "verifiedmediasnapshot.h"
#include "waveassetio.h"
#include "../project/shotmediaasset.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>

namespace sceneforge::media {
VerifiedMediaSnapshot::VerifiedMediaSnapshot() : m_directory(QStringLiteral("media-check")) {}
QString VerifiedMediaSnapshot::path() const { return m_snapshot; }
bool VerifiedMediaSnapshot::prepare(const QString& root, const project::MediaAssetDraft& asset, qint64 maximumBytes,
    const std::atomic_bool& cancelled, QString* error)
{
    m_snapshot.clear(); m_root = root; m_asset = asset;
    if (!project::validateMediaAsset(asset, error)) return false;
    if (asset.fileSize > maximumBytes || !m_directory.isValid()) {
        *error = QStringLiteral("媒体超出本次检查大小上限，或无法建立临时副本。"); return false;
    }
    const auto path = m_directory.filePath(QStringLiteral("original.") + asset.format);
    QFile snapshot(path);
    if (!snapshot.open(QIODevice::WriteOnly | QIODevice::NewOnly)) { *error = QStringLiteral("无法建立媒体检查副本。"); return false; }
    if (!copyOrVerify(&snapshot, cancelled, error)) return false;
    if (!snapshot.flush()) { *error = QStringLiteral("无法完整保存媒体检查副本。"); return false; }
    snapshot.close(); m_snapshot = path; return true;
}
bool VerifiedMediaSnapshot::copyOrVerify(QFile* destination, const std::atomic_bool& cancelled, QString* error) const
{
    if (cancelled.load()) return false;
    const auto path = safeWaveAssetFile(m_root, m_asset.relativePath);
    QFile source(path);
    if (path.isEmpty() || !source.open(QIODevice::ReadOnly) || source.size() != m_asset.fileSize) {
        *error = QStringLiteral("媒体原件缺失、位置不安全或文件长度已变化。"); return false;
    }
    QCryptographicHash hash(QCryptographicHash::Sha256); qint64 bytes = 0;
    while (!source.atEnd()) {
        if (cancelled.load()) return false;
        const auto block = source.read(1024 * 1024);
        if (block.isEmpty() || bytes + block.size() > m_asset.fileSize || (destination && destination->write(block) != block.size())) {
            *error = QStringLiteral("媒体读取不完整、长度变化或副本写入失败。"); return false;
        }
        bytes += block.size(); hash.addData(block);
    }
    if (cancelled.load()) return false;
    if (bytes != m_asset.fileSize || QString::fromLatin1(hash.result().toHex()) != m_asset.sha256) {
        *error = QStringLiteral("媒体内容与登记原件不一致，未采用本次检查结果。"); return false;
    }
    return true;
}
bool VerifiedMediaSnapshot::verifyOriginal(const std::atomic_bool& cancelled, QString* error) const
{
    return !m_snapshot.isEmpty() && copyOrVerify(nullptr, cancelled, error);
}
} // 命名空间 sceneforge::media
