#include "verifiedvisualsnapshot.h"
#include "../project/visualasset.h"
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QJsonObject>
#include <QSaveFile>

namespace sceneforge::media {
namespace {
bool fail(QString* error, const QString& message) { if (error) *error = message; return false; }
}
VerifiedVisualSnapshot::VerifiedVisualSnapshot() : m_directory(QStringLiteral("media-check")) {}
bool VerifiedVisualSnapshot::prepare(const QString& root, const QVariantMap& asset, qint64 maximumBytes,
    const std::atomic_bool& cancelled, QString* error)
{
    if (error) error->clear();
    if (!m_path.isEmpty()) return fail(error, QStringLiteral("图片原件已封存，请为新任务创建独立副本。"));
    if (cancelled.load()) return fail(error, QStringLiteral("图片原件准备已取消。"));
    if (!project::validateVisualAssets({QJsonObject::fromVariantMap(asset)}, error)) return false;
    const auto source = project::visualAssetFile(root, asset, false);
    const auto size = QFileInfo(source).size();
    if (!m_directory.isValid() || source.isEmpty() || size <= 0 || maximumBytes <= 0
        || maximumBytes > project::maximumVisualImageBytes || size > maximumBytes)
        return fail(error, QStringLiteral("图片原件缺失、位置不安全或超过本次准备的大小上限。"));
    m_root = QFileInfo(root).canonicalFilePath(); m_asset = asset; m_size = size;
    const auto target = m_directory.filePath(QStringLiteral("original.") + asset["format"].toString());
    QSaveFile copy(target);
    if (!copy.open(QIODevice::WriteOnly)) return fail(error, QStringLiteral("无法建立图片检查副本。"));
    if (!copyOrVerify(&copy, cancelled, error)) return false;
    if (!copy.commit()) return fail(error, QStringLiteral("无法完整保存图片检查副本。"));
    m_path = target; return true;
}
bool VerifiedVisualSnapshot::copyOrVerify(QIODevice* destination, const std::atomic_bool& cancelled, QString* error) const
{
    if (cancelled.load()) return fail(error, QStringLiteral("图片原件复核已取消。"));
    const auto path = project::visualAssetFile(m_root, m_asset, false);
    QFile source(path);
    if (path.isEmpty() || !source.open(QIODevice::ReadOnly) || source.size() != m_size)
        return fail(error, QStringLiteral("图片原件缺失、位置不安全或长度已变化。"));
    QCryptographicHash hash(QCryptographicHash::Sha256); qint64 total = 0;
    while (!source.atEnd()) {
        if (cancelled.load()) return fail(error, QStringLiteral("图片原件复核已取消。"));
        const auto block = source.read(1024 * 1024);
        if (block.isEmpty() || block.size() > m_size - total || (destination && destination->write(block) != block.size()))
            return fail(error, QStringLiteral("图片原件读取不完整、长度变化或副本写入失败。"));
        total += block.size(); hash.addData(block);
    }
    if (cancelled.load()) return fail(error, QStringLiteral("图片原件复核已取消。"));
    if (total != m_size || QString::fromLatin1(hash.result().toHex()) != m_asset["sha256"].toString())
        return fail(error, QStringLiteral("图片内容与登记原件不一致，未采用本次结果。"));
    return true;
}
bool VerifiedVisualSnapshot::verifyOriginal(const std::atomic_bool& cancelled, QString* error) const
{
    if (error) error->clear();
    if (m_path.isEmpty()) return fail(error, QStringLiteral("图片原件尚未完成准备。"));
    return copyOrVerify(nullptr, cancelled, error);
}
} // 命名空间 sceneforge::media
