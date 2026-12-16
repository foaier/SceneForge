#include "visualasset.h"
#include "trustderivation.h"
#include <QBuffer>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QUuid>

namespace sceneforge::project {
namespace {
constexpr qint64 maximumBytes = maximumVisualImageBytes;
bool safeParent(const QString& root, const QString& path)
{
    const auto base = QFileInfo(root).canonicalFilePath();
    const auto parent = QFileInfo(QFileInfo(path).absolutePath()).canonicalFilePath();
    if (base.isEmpty() || !parent.startsWith(base + QLatin1Char('/'), Qt::CaseInsensitive)
        || QFileInfo(path).isSymLink()) return false;
    for (auto current = QFileInfo(path).absolutePath(); current.compare(base, Qt::CaseInsensitive) != 0;
         current = QFileInfo(current).absolutePath()) {
        if (!current.startsWith(base + QLatin1Char('/'), Qt::CaseInsensitive) || QFileInfo(current).isSymLink()) return false;
    }
    return true;
}
}
bool validateVisualAssets(const QJsonArray& assets, QString* error)
{
    QString ignored;
    if (!error) error = &ignored;
    QSet<QString> ids;
    static const QRegularExpression hash(QStringLiteral("^[0-9a-f]{64}$"));
    if (assets.size() > 200) { *error = QStringLiteral("每个视觉参考最多保留 200 张候选图片。"); return false; }
    for (const auto& value : assets) {
        const auto item = value.toObject();
        const auto id = item.value("id").toString();
        const auto suffix = item.value("format").toString();
        if (!value.isObject() || QUuid::fromString(id).isNull()
            || QUuid::fromString(id).toString(QUuid::WithoutBraces) != id || ids.contains(id)
            || !QStringList{"png", "jpg"}.contains(suffix)
            || item.value("path").toString() != QStringLiteral("media/originals/visual-assets/%1.%2").arg(id, suffix)
            || !hash.match(item.value("sha256").toString()).hasMatch()
            || !QStringList{"candidate", "accepted", "rejected", "archived"}.contains(item.value("status").toString())
            || !QStringList{"unknown", "owned", "licensed"}.contains(item.value("rightsStatus").toString())
            || item.value("source").toString().trimmed().isEmpty()
            || item.value("createdAt").toString().isEmpty()) {
            *error = QStringLiteral("图片来源、身份、路径或选择状态无效。"); return false;
        }
        if (item.value("rightsStatus") == QStringLiteral("licensed") && item.value("rightsNote").toString().trimmed().isEmpty()) {
            *error = QStringLiteral("已获授权的图片需要填写授权依据与使用范围。"); return false;
        }
        for (const auto& key : item.keys()) {
            if (item.value(key).isString() && item.value(key).toString().size() > 10000) {
                *error = QStringLiteral("图片来源字段超过 10000 字符。"); return false;
            }
        }
        ids.insert(id);
    }
    return true;
}
QString visualAssetFile(const QString& root, const QVariantMap& asset, bool verifyHash)
{
    QString error;
    if (!validateVisualAssets({QJsonObject::fromVariantMap(asset)}, &error)) return {};
    const auto path = QDir(root).filePath(asset.value("path").toString());
    if (!safeParent(root, path) || !QFileInfo(path).isFile() || QFileInfo(path).size() > maximumBytes) return {};
    if (verifyHash) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) return {};
        QCryptographicHash hash(QCryptographicHash::Sha256);
        if (!hash.addData(&file) || QString::fromLatin1(hash.result().toHex()) != asset.value("sha256")) return {};
    }
    return path;
}
bool storeVisualImage(const QString& root, const QString& source, QVariantMap* asset, QString* error)
{
    QString ignored;
    if (!error) error = &ignored;
    QFile input(source);
    if (QFileInfo(source).isSymLink() || !input.open(QIODevice::ReadOnly) || input.size() <= 0 || input.size() > maximumBytes) {
        *error = QStringLiteral("请选择可读取、32 MiB 以内的 PNG/JPEG 普通文件。"); return false;
    }
    const auto bytes = input.read(maximumBytes + 1);
    if (input.error() != QFileDevice::NoError || !input.atEnd() || bytes.size() > maximumBytes) {
        *error = QStringLiteral("图片读取失败或读取期间大小变化。"); return false;
    }
    if (!asset) { *error = QStringLiteral("图片资料无效。"); return false; }
    const auto original = *asset;
    const auto id = asset->value("id").toString();
    QStringList existing;
    for (const auto& suffix : {"png", "jpg"}) {
        const auto path = QDir(root).filePath(QStringLiteral("media/originals/visual-assets/%1.%2").arg(id, suffix));
        if (!id.isEmpty() && QFileInfo::exists(path)) existing.append(path);
    }
    if (!storeVisualImageBytes(root, bytes, asset, error)) return false;
    const auto destination = QDir(root).filePath(asset->value("path").toString());
    if (preserveTrustDerivation(source, destination, asset->value("sha256").toString(), error)) return true;
    if (!existing.contains(destination)) QFile::remove(destination);
    *asset = original;
    return false;
}

bool storeVisualImageBytes(const QString& root, const QByteArray& bytes,
                           QVariantMap* asset, QString* error)
{
    QString ignored;
    if (!error) error = &ignored;
    if (!asset || bytes.isEmpty() || bytes.size() > maximumBytes) {
        *error = QStringLiteral("图片候选为空或超过 32 MiB。"); return false;
    }
    QBuffer buffer;
    buffer.setData(bytes); buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer);
    const auto format = reader.format();
    const auto size = reader.size();
    if ((format != "png" && format != "jpeg") || !size.isValid() || qint64(size.width()) * size.height() > maximumVisualImagePixels
        || reader.read().isNull()) { *error = QStringLiteral("图片无法解码、格式不支持或超过 1600 万像素。"); return false; }
    const auto directory = QDir(root).filePath("media/originals/visual-assets");
    // 建目录前先拒绝已存在的链接祖先，避免在作品之外产生副作用。
    for (const auto& part : {QStringLiteral("media"), QStringLiteral("media/originals"), QStringLiteral("media/originals/visual-assets")}) {
        if (QFileInfo(QDir(root).filePath(part)).isSymLink()) {
            *error = QStringLiteral("图片目录包含链接，请先整理作品目录。"); return false;
        }
    }
    if (!QDir().mkpath(directory) || !safeParent(root, directory + "/candidate")) {
        *error = QStringLiteral("无法建立安全的作品图片目录。"); return false;
    }
    if (asset->value("id").toString().isEmpty()) asset->insert("id", QUuid::createUuid().toString(QUuid::WithoutBraces));
    asset->insert("format", format == "png" ? "png" : "jpg");
    const auto relative = QStringLiteral("media/originals/visual-assets/%1.%2").arg(asset->value("id").toString(), asset->value("format").toString());
    asset->insert("path", relative);
    const auto digest = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
    if (!asset->value("sha256").toString().isEmpty() && asset->value("sha256") != digest) {
        *error = QStringLiteral("补回图片与原记录的摘要不一致，未写入。"); return false;
    }
    asset->insert("sha256", digest);
    if (!validateVisualAssets({QJsonObject::fromVariantMap(*asset)}, error)) return false;
    const auto destination = QDir(root).filePath(relative);
    if (!safeParent(root, destination)) {
        *error = QStringLiteral("图片目标位置包含链接或已离开作品目录，未写入。"); return false;
    }
    if (QFileInfo::exists(destination)) {
        if (!visualAssetFile(root, *asset).isEmpty()) return true;
        *error = QStringLiteral("图片位置已有不同文件，不会覆盖。"); return false;
    }
    QSaveFile output(destination);
    if (!output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size() || !output.commit()) {
        *error = QStringLiteral("无法保存图片副本，原件保持不变。"); return false;
    }
    return true;
}
} // 命名空间 sceneforge::project
