#include "sequencepicturecache.h"
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QStandardPaths>

namespace sceneforge::media {
QString defaultSequencePictureCacheRoot()
{ return QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation)).filePath("sequence-previews-v1"); }
QByteArray sequenceRendererDigest(const QString& worker, const std::atomic_bool& cancelled)
{
    const QFileInfo executable(worker);
    if (!executable.isFile() || executable.isSymLink() || executable.isJunction()) return {};
    const QDir root(executable.absolutePath()); QStringList names;
    QDirIterator files(root.path(), QDir::Files | QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (files.hasNext()) {
        files.next(); const auto info = files.fileInfo();
        if (info.isSymLink() || info.isJunction() || cancelled.load()) return {};
        if (info.isFile()) names.append(root.relativeFilePath(info.absoluteFilePath()));
        if (names.size() > 256) return {};
    }
    names.sort(); QCryptographicHash hash(QCryptographicHash::Sha256); QElapsedTimer clock; clock.start(); qint64 total = 0;
    // 每次任务核对完整隔离组件包，防止同名引擎或色彩模块升级后复用旧图像。
    for (const auto& name : names) {
        QFile file(root.filePath(name)); if (!file.open(QIODevice::ReadOnly)) return {};
        total += file.size(); if (total > 1024LL * 1024 * 1024) return {};
        hash.addData(name.toUtf8()); hash.addData(QByteArray(1, '\0')); hash.addData(QByteArray::number(file.size()));
        QCryptographicHash part(QCryptographicHash::Sha256);
        while (!file.atEnd()) {
            if (cancelled.load() || clock.elapsed() >= 30000) return {};
            const auto bytes = file.read(1024 * 1024); if (bytes.isEmpty()) return {};
            part.addData(bytes);
        }
        hash.addData(part.result());
    }
    return names.isEmpty() ? QByteArray{} : hash.result();
}
QByteArray sequencePictureCacheKey(const SequencePictureRequest& request, const QByteArray& rendererDigest)
{
    // 尚未封存系统字体文件身份，含标题时每次重绘，避免字体变更后复用旧字形。
    if (rendererDigest.size() != 32 || !request.snapshot.subtitles.isEmpty() || project::sequenceGraphicsUseFonts(request.snapshot.sequence.graphicTracks)) return {};
    QByteArray encoded; if (!encodeSequencePictureRequest(request, &encoded, nullptr)) return {};
    auto value = QJsonDocument::fromJson(encoded).object(); auto snapshot = value["snapshot"].toObject();
    QJsonArray sources;
    for (const auto& item : snapshot["sources"].toArray()) {
        auto source = item.toObject(); source.remove("originalPath"); source.remove("audioPath");
        if (source.contains("proxy")) { auto proxy = source["proxy"].toObject(); proxy.remove("path"); source["proxy"] = proxy; }
        sources.append(source);
    }
    snapshot["sources"] = sources;
    if (snapshot.contains("images")) {
        QJsonArray images;
        for (const auto& item : snapshot["images"].toArray()) { auto source = item.toObject(); source.remove("path"); images.append(source); }
        snapshot["images"] = images;
    }
    value["snapshot"] = snapshot;
    value["renderer"] = QString::fromLatin1(rendererDigest.toHex());
    value["cachePolicy"] = "sequence-picture-cache-v1";
    // 任务临时路径不可作为跨次身份；完整剪辑、来源探测、内容摘要、显示范围和引擎摘要必须保留。
    return QCryptographicHash::hash(QJsonDocument(value).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256);
}
} // 命名空间 sceneforge::media
