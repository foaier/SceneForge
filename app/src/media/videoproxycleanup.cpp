#include "videoproxycleanup.h"
#include "videoproxycatalog_p.h"
#include "videoproxystore.h"
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <algorithm>

namespace sceneforge::media {
namespace {
using namespace proxycatalog;
QString receiptPath(const QString& root, const VideoProxyRecord& record)
{ return QDir(root).filePath(record.id + ".proxy.json"); }
bool readRecord(const QString& path, VideoProxyRecord* output, QString* error)
{
    QFile file(path);
    if (!plain(path) || !file.open(QIODevice::ReadOnly) || file.size() <= 0 || file.size() > 65536)
        return fail(error, QStringLiteral("代理清理遇到不可核验的登记或回执，请先检查目录。"));
    QJsonParseError parse; const auto json = QJsonDocument::fromJson(file.read(65537), &parse);
    return (parse.error == QJsonParseError::NoError && json.isObject() && readVideoProxyRecord(json.object(), output, error))
        || fail(error, QStringLiteral("代理清理遇到损坏的登记或回执，未删除内容。"));
}
bool inspectLocked(const QString& root, const std::atomic_bool& cancelled, VideoProxyCleanupPlan* output, QString* error)
{
    VideoProxyCleanupPlan plan; plan.root = root;
    QElapsedTimer clock; clock.start();
    QStringList names;
    QDirIterator iterator(root, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
    while (iterator.hasNext()) {
        iterator.next();
        if (cancelled.load() || names.size() >= 8192 || clock.elapsed() >= 180000)
            return fail(error, QStringLiteral("代理清理检查已取消或目录超过 8192 项检查范围。"));
        if (iterator.fileName() != ".catalog.lock") names.append(iterator.fileName());
    }
    std::sort(names.begin(), names.end());
    QSet<QString> referenced;
    QVector<VideoProxyRecord> receipts;
    QJsonArray inventory;
    for (const auto& name : names) {
        if (cancelled.load()) return fail(error, QStringLiteral("代理清理检查已取消。"));
        const auto path = QDir(root).filePath(name); const QFileInfo info(path);
        QJsonObject item{{"name", name}, {"size", QString::number(info.size())}, {"plain", plain(path)}};
        // UUID.流号.json 是活动登记；UUID.proxy.json 是归属回执。不明命名仅计数并保留。
        // Windows 文件名不区分大小写；不能漏认仅大小写变化的当前登记。
        const auto parts = name.toLower().split('.');
        bool streamOk = false;
        const int stream = parts.size() == 3 ? parts[1].toInt(&streamOk) : -1;
        const bool active = parts.size() == 3 && validId(parts[0]) && streamOk
            && stream >= 0 && stream <= 255 && QString::number(stream) == parts[1] && parts[2] == "json";
        const bool receipt = parts.size() == 3 && validId(parts[0]) && parts[1] == "proxy" && parts[2] == "json";
        if (active || receipt) {
            VideoProxyRecord record;
            if (!readRecord(path, &record, error)) return false;
            if ((active && (record.assetId != parts[0] || record.source.streamIndex != stream)) || (receipt && record.id != parts[0]))
                return fail(error, QStringLiteral("代理登记或回执与文件身份不一致，未删除内容。"));
            item["record"] = videoProxyRecordJson(record);
            if (active) referenced.insert(record.id);
            else receipts.append(record);
        }
        inventory.append(item);
    }
    plan.retainedFiles = int(names.size());
    qint64 verifiedBytes = 0;
    for (const auto& record : receipts) {
        if (cancelled.load() || clock.elapsed() >= 180000)
            return fail(error, QStringLiteral("代理清理检查已取消或超时，请缩小目录后重试。"));
        if (referenced.contains(record.id)) continue;
        const auto path = storedVideoProxyPath(root, record); const QFileInfo info(path);
        const bool present = info.exists() || info.isSymLink() || info.isJunction();
        if (present) {
            if (record.proxy.fileSize > 8LL * 1024 * 1024 * 1024 - verifiedBytes)
                return fail(error, QStringLiteral("待核验的旧代理超过本次 8 GiB 检查范围，未删除内容。"));
            verifiedBytes += record.proxy.fileSize;
            QString ignored;
            // 同名但字节变化的副本没有清理权限；保留并计入未清理项。
            if (!transfer(path, record.proxy, nullptr, cancelled, &ignored)) {
                if (cancelled.load()) return fail(error, QStringLiteral("代理清理检查已取消。"));
                continue;
            }
        }
        plan.entries.append({record, present});
        plan.bytes += present ? record.proxy.fileSize : 0;
        plan.retainedFiles -= present ? 2 : 1;
    }
    if (cancelled.load() || clock.elapsed() >= 180000) return fail(error, QStringLiteral("代理清理检查已取消或超时。"));
    plan.catalogDigest = QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(inventory).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
    *output = std::move(plan); return true;
}
QJsonArray selected(const VideoProxyCleanupPlan& plan)
{
    QJsonArray result;
    for (const auto& entry : plan.entries) result.append(QJsonObject{{"record", videoProxyRecordJson(entry.record)}, {"present", entry.payloadPresent}});
    return result;
}
}
bool inspectVideoProxyCleanup(const QString& root, const std::atomic_bool& cancelled, VideoProxyCleanupPlan* output, QString* error)
{
    if (error) error->clear();
    if (!output || cancelled.load()) return fail(error, QStringLiteral("代理清理检查已取消或缺少输出。"));
    if (!QFileInfo::exists(root) && !QFileInfo(root).isSymLink() && !QFileInfo(root).isJunction())
        return fail(error, QStringLiteral("当前作品还没有代理目录，无需清理。"));
    if (!openRoot(root, false, error)) return false;
    QLockFile lock(QDir(root).filePath(".catalog.lock"));
    return lockCatalog(root, lock, error) && inspectLocked(root, cancelled, output, error);
}
bool cleanVideoProxies(const VideoProxyCleanupPlan& reviewed, const std::atomic_bool& cancelled,
    VideoProxyCleanupResult* output, QString* error)
{
    if (error) error->clear();
    if (!output) return fail(error, QStringLiteral("代理清理缺少结果输出。"));
    *output = {};
    if (cancelled.load() || !openRoot(reviewed.root, false, error)) return fail(error, QStringLiteral("代理清理已取消或目录不可用。"));
    QLockFile lock(QDir(reviewed.root).filePath(".catalog.lock"));
    if (!lockCatalog(reviewed.root, lock, error)) return false;
    VideoProxyCleanupPlan actual;
    if (!inspectLocked(reviewed.root, cancelled, &actual, error)) return false;
    if (actual.catalogDigest != reviewed.catalogDigest || selected(actual) != selected(reviewed)
        || actual.bytes != reviewed.bytes || actual.retainedFiles != reviewed.retainedFiles)
        return fail(error, QStringLiteral("代理目录或清理范围已变化，请重新检查并确认。"));
    for (const auto& entry : actual.entries) {
        if (cancelled.load()) return fail(error, QStringLiteral("代理清理已取消；已经移除的旧副本不恢复，原件与当前代理保持。"));
        const auto path = storedVideoProxyPath(actual.root, entry.record);
        const auto receipt = receiptPath(actual.root, entry.record);
        VideoProxyRecord currentReceipt;
        if (!openRoot(actual.root, false, error) || !readRecord(receipt, &currentReceipt, error)
            || videoProxyRecordJson(currentReceipt) != videoProxyRecordJson(entry.record))
            return fail(error, QStringLiteral("代理回执发生变化，已停止后续清理。"));
        if (entry.payloadPresent) {
            if (!transfer(path, entry.record.proxy, nullptr, cancelled, error) || cancelled.load() || !plain(path) || !QFile::remove(path))
                return fail(error, QStringLiteral("旧代理无法核验或移除，已停止后续清理。"));
            output->removedBytes += entry.record.proxy.fileSize; ++output->removedFiles;
        } else if (QFileInfo::exists(path) || QFileInfo(path).isSymLink() || QFileInfo(path).isJunction())
            return fail(error, QStringLiteral("原先缺失的旧代理重新出现，已停止后续清理。"));
        if (!plain(receipt) || !QFile::remove(receipt)) return fail(error, QStringLiteral("旧代理回执无法移除，可重新检查后重试。"));
        ++output->removedFiles;
    }
    return true;
}
} // 命名空间 sceneforge::media
