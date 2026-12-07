#include "sequencepicturecache.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QLockFile>
#include <QSaveFile>
#include <algorithm>

namespace sceneforge::media {
namespace {
constexpr auto marker = "SceneForge sequence preview cache v1\n";
constexpr qint64 maximumHeader = 65536;
bool plain(const QFileInfo& info, bool directory = false)
{
    return info.isAbsolute() && !info.isSymLink() && !info.isJunction() && (directory ? info.isDir() : info.isFile())
        && QDir::cleanPath(info.absoluteFilePath()).compare(QDir::cleanPath(info.canonicalFilePath()),
#ifdef Q_OS_WIN
            Qt::CaseInsensitive
#else
            Qt::CaseSensitive
#endif
        ) == 0;
}
QString entryPath(const QString& root, const QByteArray& key)
{ return QDir(root).filePath(QString::fromLatin1(key.toHex()) + ".sgpreview"); }
bool openRoot(const QString& root)
{
    if (!QFileInfo(root).isAbsolute()) return false;
    // 仅在空目录创建归属标识；遇到其他内容或目录重定向时禁用缓存。
    if (!QFileInfo::exists(root) && !QDir().mkpath(root)) return false;
    if (!plain(QFileInfo(root), true)) return false;
    const auto path = QDir(root).filePath(".sceneforge-preview-cache");
    if (!QFileInfo::exists(path)) {
        if (!QDir(root).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty()) return false;
        QFile file(path); if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly)
            || file.write(marker) != qint64(qstrlen(marker)) || !file.flush()) return false;
    }
    QFile file(path); return plain(QFileInfo(path)) && file.open(QIODevice::ReadOnly) && file.read(128) == QByteArray(marker);
}
bool readHeader(QFile& file, const QByteArray& key, QJsonObject* result)
{
    if (!plain(QFileInfo(file.fileName())) || !file.open(QIODevice::ReadOnly)) return false;
    const auto line = file.readLine(maximumHeader + 1);
    if (line.size() > maximumHeader || !line.endsWith('\n')) return false;
    QJsonParseError parse; const auto document = QJsonDocument::fromJson(line, &parse);
    if (parse.error != QJsonParseError::NoError || !document.isObject()) return false;
    const auto object = document.object();
    if (object.size() != 3 || object["format"] != QJsonValue("sceneforge-preview-v1")
        || object["key"] != QJsonValue(QString::fromLatin1(key.toHex())) || !object["receipt"].isObject()) return false;
    *result = object; return true;
}
bool transfer(QFile& input, QIODevice& output, const SequencePictureReceipt& receipt, const std::atomic_bool& cancelled)
{
    if (input.size() - input.pos() != receipt.byteCount) return false;
    QElapsedTimer clock; clock.start(); QCryptographicHash all(QCryptographicHash::Sha256);
    const qint64 frameBytes = qint64(receipt.width) * receipt.height * 8;
    for (const auto& expected : receipt.frameSha256) {
        qint64 remaining = frameBytes; QCryptographicHash frame(QCryptographicHash::Sha256);
        while (remaining > 0) {
            if (cancelled.load() || clock.elapsed() >= 180000) return false;
            const auto bytes = input.read(std::min<qint64>(remaining, 1024 * 1024));
            if (bytes.isEmpty() || output.write(bytes) != bytes.size()) return false;
            frame.addData(bytes); all.addData(bytes); remaining -= bytes.size();
        }
        if (QString::fromLatin1(frame.result().toHex()) != expected) return false;
    }
    return !cancelled.load() && input.atEnd() && QString::fromLatin1(all.result().toHex()) == receipt.sha256;
}
QByteArray fileKey(const QFileInfo& info)
{
    if (!plain(info) || info.suffix() != "sgpreview") return {};
    const auto text = info.completeBaseName().toLatin1(); const auto key = QByteArray::fromHex(text);
    return key.size() == 32 && key.toHex() == text ? key : QByteArray{};
}
bool owned(const QFileInfo& info)
{
    const auto key = fileKey(info); if (key.isEmpty()) return false;
    QFile file(info.absoluteFilePath()); QJsonObject object; return readHeader(file, key, &object);
}
bool makeRoom(const QString& root, const QString& target, qint64 incoming, qint64 budget, const std::atomic_bool& cancelled)
{
    if (budget <= 0 || budget > 4LL * 1024 * 1024 * 1024 || incoming > budget) return false;
    auto entries = QDir(root).entryInfoList(QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDir::Time | QDir::Reversed);
    if (entries.size() > 4096) return false;
    qint64 total = 0;
    for (const auto& entry : entries) if (entry.absoluteFilePath() != target) total += entry.size();
    for (const auto& entry : entries) {
        if (cancelled.load()) return false;
        if (total <= budget - incoming) return true;
        if (entry.absoluteFilePath() != target && owned(entry) && QFile::remove(entry.absoluteFilePath())) total -= entry.size();
    }
    return total <= budget - incoming;
}
}
SequenceCacheRead restoreSequencePictures(const SequencePictureCacheOptions& options, const QByteArray& key,
    const SequencePictureRequest& request, const QString& destination, const std::atomic_bool& cancelled, SequencePictureReceipt* receipt)
{
    if (!receipt || key.size() != 32 || key != sequencePictureCacheKey(request, options.rendererDigest)
        || cancelled.load() || !openRoot(options.root)) return SequenceCacheRead::Unavailable;
    QLockFile lock(QDir(options.root).filePath("cache.lock")); if (!lock.tryLock(0)) return SequenceCacheRead::Unavailable;
    const auto path = entryPath(options.root, key);
    if (!QFileInfo::exists(path)) return SequenceCacheRead::Miss;
    QFile input(path); QJsonObject object; SequencePictureReceipt parsed;
    if (!readHeader(input, key, &object) || !readSequencePictureReceipt(object["receipt"].toObject(), request, key, &parsed, nullptr))
        return SequenceCacheRead::Damaged;
    QFile output(destination);
    if (!output.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return SequenceCacheRead::Unavailable;
    if (!transfer(input, output, parsed, cancelled) || !output.flush()) {
        output.close(); output.remove(); return SequenceCacheRead::Damaged;
    }
    output.close(); input.setFileTime(QDateTime::currentDateTimeUtc(), QFileDevice::FileModificationTime);
    *receipt = std::move(parsed); return SequenceCacheRead::Hit;
}
bool storeSequencePictures(const SequencePictureCacheOptions& options, const QByteArray& key,
    const SequencePictureRequest& request, const QString& source, const SequencePictureReceipt& receipt, const std::atomic_bool& cancelled)
{
    if (key.size() != 32 || key != sequencePictureCacheKey(request, options.rendererDigest) || cancelled.load() || !openRoot(options.root)) return false;
    const auto receiptJson = sequencePictureReceiptJson(receipt, key); SequencePictureReceipt checked;
    if (!readSequencePictureReceipt(receiptJson, request, key, &checked, nullptr)) return false;
    QLockFile lock(QDir(options.root).filePath("cache.lock")); if (!lock.tryLock(0)) return false;
    const auto target = entryPath(options.root, key);
    if (QFileInfo::exists(target) && !owned(QFileInfo(target))) return false;
    const auto header = QJsonDocument(QJsonObject{{"format", "sceneforge-preview-v1"},
        {"key", QString::fromLatin1(key.toHex())}, {"receipt", receiptJson}}).toJson(QJsonDocument::Compact) + '\n';
    if (header.size() > maximumHeader || !makeRoom(options.root, target, header.size() + receipt.byteCount, options.maximumBytes, cancelled)) return false;
    QFile input(source); if (!plain(QFileInfo(source)) || !input.open(QIODevice::ReadOnly)) return false;
    QSaveFile output(target); output.setDirectWriteFallback(false);
    if (!output.open(QIODevice::WriteOnly) || output.write(header) != header.size() || !transfer(input, output, receipt, cancelled)) return false;
    return !cancelled.load() && output.commit();
}
bool clearSequencePictureCache(const QString& root, QString* error)
{
    if (error) error->clear();
    const auto fail = [&] { if (error) *error = QStringLiteral("预览缓存正被占用、目录不可核验或部分文件无法清理；原件未改动。"); return false; };
    if (!QFileInfo::exists(root)) return true;
    if (!openRoot(root)) return fail();
    QLockFile lock(QDir(root).filePath("cache.lock")); if (!lock.tryLock(0)) return fail();
    bool success = true;
    for (const auto& info : QDir(root).entryInfoList(QDir::Files | QDir::Hidden | QDir::NoSymLinks))
        if (owned(info) && !QFile::remove(info.absoluteFilePath())) success = false;
    return success || fail();
}
} // 命名空间 sceneforge::media
