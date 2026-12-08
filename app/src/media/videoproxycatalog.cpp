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

namespace sceneforge::media::proxycatalog {
constexpr auto markerName = ".sceneforge-video-proxies";
constexpr auto marker = "SceneForge asset video proxies v1\n";
constexpr qint64 maximumCatalogBytes = 8LL * 1024 * 1024 * 1024;
bool fail(QString* error, const QString& message) { if (error) *error = message; return false; }
bool plain(const QString& path, bool directory)
{
    const QFileInfo info(path);
    return info.isAbsolute() && !info.isSymLink() && !info.isJunction() && (directory ? info.isDir() : info.isFile())
        && !QDir::fromNativeSeparators(path).startsWith("//")
        && QDir::cleanPath(info.absoluteFilePath()).compare(QDir::cleanPath(info.canonicalFilePath()), Qt::CaseInsensitive) == 0;
}
bool validId(const QString& id) { const QUuid parsed(id); return !parsed.isNull() && parsed.toString(QUuid::WithoutBraces) == id; }
QString recordPath(const QString& root, const QString& assetId, int stream)
{
    if (!validId(assetId) || stream < 0 || stream > 255 || !QDir::isAbsolutePath(root)) return {};
    return QDir(root).filePath(assetId + "." + QString::number(stream) + ".json");
}
bool openRoot(const QString& root, bool create, QString* error)
{
    if (!QDir::isAbsolutePath(root) || QDir::fromNativeSeparators(root).startsWith("//"))
        return fail(error, QStringLiteral("代理登记目录须为本机普通目录。"));
    if (!QFileInfo::exists(root) && create) {
        auto parent = QFileInfo(root).absolutePath();
        while (!QFileInfo::exists(parent)) {
            const auto next = QFileInfo(parent).absolutePath();
            if (parent == next) return fail(error, QStringLiteral("代理目录缺少有效父目录。"));
            parent = next;
        }
        if (!plain(parent, true) || !QDir().mkpath(root)) return fail(error, QStringLiteral("无法建立代理登记目录。"));
    }
    if (!plain(root, true)) return fail(error, QStringLiteral("代理目录不存在、已重定向或无法读取。"));
    const auto path = QDir(root).filePath(markerName);
    if (!QFileInfo::exists(path) && create) {
        if (!QDir(root).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot).isEmpty())
            return fail(error, QStringLiteral("代理目录已有未识别内容，未将其作为代理目录使用。"));
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly) || file.write(marker) != qint64(qstrlen(marker)) || !file.flush())
            return fail(error, QStringLiteral("无法写入代理目录归属标识。"));
    }
    QFile file(path);
    if (!plain(path) || !file.open(QIODevice::ReadOnly) || file.size() != qint64(qstrlen(marker)) || file.read(128) != QByteArray(marker))
        return fail(error, QStringLiteral("代理目录归属标识无效，未读取或覆盖其中内容。"));
    return true;
}
bool transfer(const QString& path, const DecodedStreamProbe& expected, QIODevice* destination,
    const std::atomic_bool& cancelled, QString* error)
{
    QFile file(path);
    if (!plain(path) || !file.open(QIODevice::ReadOnly) || file.size() != expected.fileSize)
        return fail(error, QStringLiteral("代理文件缺失、位置不安全或大小与登记不符。"));
    QElapsedTimer clock; clock.start(); QCryptographicHash hash(QCryptographicHash::Sha256); qint64 size = 0;
    while (!file.atEnd()) {
        if (cancelled.load() || clock.elapsed() >= 180000) return fail(error, QStringLiteral("代理核验已取消或超时。"));
        const auto block = file.read(1024 * 1024);
        if (block.isEmpty() || block.size() > expected.fileSize - size || (destination && destination->write(block) != block.size()))
            return fail(error, QStringLiteral("代理读取或复制失败，未采用不完整内容。"));
        size += block.size(); hash.addData(block);
    }
    if (cancelled.load() || size != expected.fileSize || QString::fromLatin1(hash.result().toHex()) != expected.sha256)
        return fail(error, QStringLiteral("代理内容与登记不符或任务已取消，请重新生成或选择正确副本。"));
    return true;
}
bool lockCatalog(const QString& root, QLockFile& lock, QString* error)
{
    const auto path = QDir(root).filePath(".catalog.lock");
    if (QFileInfo(path).isSymLink() || QFileInfo(path).isJunction() || (QFileInfo::exists(path) && !plain(path)))
        return fail(error, QStringLiteral("代理登记锁的位置不安全。"));
    lock.setStaleLockTime(0);
    return lock.tryLock(0) || fail(error, QStringLiteral("代理登记正在被其他任务使用，请稍后重试。"));
}
bool checkCapacity(const QString& root, qint64 additional, int addedEntries, QString* error)
{
    QDirIterator entries(root, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
    qint64 size = additional; int count = 0;
    while (entries.hasNext()) {
        entries.next(); const auto info = entries.fileInfo();
        if (++count > 4096 - addedEntries || !plain(info.absoluteFilePath()) || info.size() > maximumCatalogBytes - size)
            return fail(error, QStringLiteral("代理目录超过 8 GiB／4096 项限额或包含异常内容，请先整理可重建代理副本。"));
        size += info.size();
    }
    return true;
}
} // 命名空间 sceneforge::media::proxycatalog
