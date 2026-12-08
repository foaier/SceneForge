#include "videoproxystore.h"
#include "videoproxycatalog_p.h"
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLockFile>
#include <QSaveFile>
#include <QUuid>

namespace sceneforge::media {
namespace {
using namespace proxycatalog;
bool sameRecord(const VideoProxyRecord& a, const VideoProxyRecord& b) { return videoProxyRecordJson(a) == videoProxyRecordJson(b); }
}
QString storedVideoProxyPath(const QString& root, const VideoProxyRecord& record)
{
    if (!QDir::isAbsolutePath(root) || !validId(record.id)) return {};
    return QDir(root).filePath(record.id + ".mkv");
}
VideoProxyStoreState loadVideoProxyRecord(const QString& root, const QString& assetId, int stream,
    VideoProxyRecord* output, QString* error)
{
    if (error) error->clear();
    const auto path = recordPath(root, assetId, stream);
    if (!output || path.isEmpty()) { fail(error, QStringLiteral("代理来源身份无效。")); return VideoProxyStoreState::Invalid; }
    const QFileInfo rootInfo(root);
    if (!rootInfo.exists() && !rootInfo.isSymLink() && !rootInfo.isJunction()) return VideoProxyStoreState::Missing;
    if (!openRoot(root, false, error)) return VideoProxyStoreState::Invalid;
    const QFileInfo info(path);
    if (!info.exists() && !info.isSymLink() && !info.isJunction()) return VideoProxyStoreState::Missing;
    QFile file(path);
    if (!plain(path) || !file.open(QIODevice::ReadOnly) || file.size() <= 0 || file.size() > 65536) {
        fail(error, QStringLiteral("代理登记文件无效或超出大小限额。")); return VideoProxyStoreState::Invalid;
    }
    QJsonParseError parse; const auto json = QJsonDocument::fromJson(file.read(65537), &parse); VideoProxyRecord record;
    if (parse.error != QJsonParseError::NoError || !json.isObject() || !readVideoProxyRecord(json.object(), &record, error)
        || record.assetId != assetId || record.source.streamIndex != stream) {
        fail(error, QStringLiteral("代理登记损坏或不属于所选素材和媒体流。")); return VideoProxyStoreState::Invalid;
    }
    *output = std::move(record); return VideoProxyStoreState::Registered;
}
bool verifyStoredVideoProxy(const QString& root, const VideoProxyRecord& record, const std::atomic_bool& cancelled, QString* error)
{
    if (error) error->clear();
    VideoProxyRecord current;
    if (loadVideoProxyRecord(root, record.assetId, record.source.streamIndex, &current, error) != VideoProxyStoreState::Registered
        || !sameRecord(record, current)) return fail(error, QStringLiteral("代理登记已变化或不可用，请重新读取。"));
    return transfer(storedVideoProxyPath(root, record), record.proxy, nullptr, cancelled, error);
}
bool saveVideoProxy(const QString& root, const VideoProxyRecord& record, const QString& mediaPath,
    const std::atomic_bool& cancelled, QString* error, const VideoProxySaveGuard& guard)
{
    if (error) error->clear();
    VideoProxyRecord checked;
    if (!readVideoProxyRecord(videoProxyRecordJson(record), &checked, error)) return false;
    if (cancelled.load()) return fail(error, QStringLiteral("代理登记已取消。"));
    if (!openRoot(root, true, error)) return false;
    QLockFile lock(QDir(root).filePath(".catalog.lock")); if (!lockCatalog(root, lock, error)) return false;
    VideoProxyRecord old;
    const auto state = loadVideoProxyRecord(root, record.assetId, record.source.streamIndex, &old, error);
    if (state == VideoProxyStoreState::Invalid) return false;
    if (guard.enforcePrevious && ((state == VideoProxyStoreState::Registered) != guard.previous.has_value()
        || (guard.previous && !sameRecord(old, *guard.previous))))
        return fail(error, QStringLiteral("代理登记已被其他任务更新，请重新检查；本次未替换它。"));
    // 预留新媒体、独立归属回执及原子登记暂存；按写入峰值计算容量。
    if (!checkCapacity(root, record.proxy.fileSize + 2 * 65536, 3, error)) return false;
    const auto path = storedVideoProxyPath(root, record); QFile file(path);
    const auto receiptPath = QDir(root).filePath(record.id + ".proxy.json");
    if (QFileInfo::exists(receiptPath) || QFileInfo(receiptPath).isSymLink() || QFileInfo(receiptPath).isJunction())
        return fail(error, QStringLiteral("代理归属回执已经存在，请使用新的代理身份。"));
    if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return fail(error, QStringLiteral("代理目标已存在或不可写，未覆盖已有副本。"));
    // 仅清理本次成功独占创建的文件，旧版本和不明内容不在删除范围内。
    bool receiptCreated = false;
    const auto discard = [&] {
        file.close();
        if (receiptCreated && plain(receiptPath)) QFile::remove(receiptPath);
        if (plain(path)) QFile::remove(path);
        return false;
    };
    if (!transfer(mediaPath, record.proxy, &file, cancelled, error) || !file.flush()) {
        if (error && error->isEmpty()) *error = QStringLiteral("代理复制未完整写入。");
        return discard();
    }
    file.close();
    if (!transfer(path, record.proxy, nullptr, cancelled, error) || !openRoot(root, false, error)) return discard();
    const auto manifestPath = recordPath(root, record.assetId, record.source.streamIndex);
    if (guard.beforeCommit && !guard.beforeCommit(error)) return discard();
    if (QFileInfo::exists(manifestPath) && !plain(manifestPath)) { fail(error, QStringLiteral("代理登记位置发生变化。")); return discard(); }
    const auto bytes = QJsonDocument(videoProxyRecordJson(record)).toJson(QJsonDocument::Compact);
    // 每份新代理保留不可覆盖的完整回执，旧登记被替换后仍可证明旧副本归属。
    QFile receipt(receiptPath);
    receiptCreated = receipt.open(QIODevice::WriteOnly | QIODevice::NewOnly);
    const bool receiptWritten = receiptCreated && receipt.write(bytes) == bytes.size() && receipt.flush();
    receipt.close();
    if (!receiptWritten) { fail(error, QStringLiteral("代理归属回执写入失败，旧登记保持。")); return discard(); }
    QSaveFile manifest(manifestPath); manifest.setDirectWriteFallback(false);
    if (cancelled.load() || !manifest.open(QIODevice::WriteOnly) || manifest.write(bytes) != bytes.size()
        || !manifest.flush() || cancelled.load() || !manifest.commit()) {
        fail(error, QStringLiteral("代理登记写入失败或已取消，旧登记保持。")); return discard();
    }
    return true;
}
bool reconnectVideoProxy(const QString& root, const VideoProxyRecord& expected, const QString& selectedPath,
    const std::atomic_bool& cancelled, QString* error, const std::function<bool(QString*)>& beforeCommit)
{
    if (error) error->clear();
    if (!openRoot(root, false, error)) return false;
    QLockFile lock(QDir(root).filePath(".catalog.lock")); if (!lockCatalog(root, lock, error)) return false;
    VideoProxyRecord current;
    if (loadVideoProxyRecord(root, expected.assetId, expected.source.streamIndex, &current, error) != VideoProxyStoreState::Registered
        || !sameRecord(current, expected)) return fail(error, QStringLiteral("代理登记已变化，请重新读取后选择副本。"));
    const auto path = storedVideoProxyPath(root, expected);
    if (QFileInfo::exists(path) || QFileInfo(path).isSymLink() || QFileInfo(path).isJunction())
        return fail(error, QStringLiteral("已登记位置仍有文件，请先检查现有副本；重连不覆盖它。"));
    if (!checkCapacity(root, expected.proxy.fileSize, 1, error)) return false;
    QFile destination(path);
    if (!destination.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return fail(error, QStringLiteral("代理重连位置不可写。"));
    const bool copied = transfer(selectedPath, expected.proxy, &destination, cancelled, error) && destination.flush(); destination.close();
    if (!copied || !verifyStoredVideoProxy(root, expected, cancelled, error) || (beforeCommit && !beforeCommit(error)) || cancelled.load()) {
        if (plain(path)) QFile::remove(path);
        if (error && error->isEmpty()) *error = QStringLiteral("代理重连未完整写入。");
        return false;
    }
    return true;
}
} // 命名空间 sceneforge::media
