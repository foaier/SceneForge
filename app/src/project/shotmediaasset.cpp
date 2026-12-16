#include "shotmediaasset.h"
#include "trustderivation.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QUuid>

#include <algorithm>

namespace sceneforge::project {
namespace {

constexpr qint64 maximumAssetSize = 20LL * 1024LL * 1024LL * 1024LL;
constexpr qint64 hashChunkSize = 1024LL * 1024LL;

QStringList supportedFormats(const QString& mediaType)
{
    if (mediaType == QStringLiteral("video")) {
        return {QStringLiteral("mp4"), QStringLiteral("mov"), QStringLiteral("m4v"), QStringLiteral("mkv")};
    }
    if (mediaType == QStringLiteral("audio")) {
        return {QStringLiteral("wav"), QStringLiteral("mp3"), QStringLiteral("m4a"),
                QStringLiteral("aac")};
    }
    if (mediaType == QStringLiteral("subtitle")) {
        return {QStringLiteral("srt"), QStringLiteral("vtt")};
    }
    return {};
}

void assignError(QString* error, const QString& message)
{
    if (error != nullptr) {
        *error = message;
    }
}

} // namespace

bool isShotMediaType(const QString& mediaType)
{
    return mediaType == QStringLiteral("video")
           || mediaType == QStringLiteral("audio")
           || mediaType == QStringLiteral("subtitle");
}

bool isShotMediaUsage(const QString& mediaType, const QString& usage)
{
    if (mediaType == QStringLiteral("video")) {
        return usage == QStringLiteral("picture")
               || usage == QStringLiteral("video_reference")
               || usage == QStringLiteral("video_candidate");
    }
    if (mediaType == QStringLiteral("audio")) {
        return usage == QStringLiteral("dialogue")
               || usage == QStringLiteral("narration")
               || usage == QStringLiteral("sound_effect")
               || usage == QStringLiteral("music")
               || usage == QStringLiteral("ambience")
               || usage == QStringLiteral("audio_other");
    }
    return mediaType == QStringLiteral("subtitle")
           && (usage == QStringLiteral("subtitle")
               || usage == QStringLiteral("subtitle_reference"));
}

bool validateMediaAsset(const MediaAssetDraft& asset, QString* error)
{
    const QString normalizedFormat = asset.format.trimmed().toLower();
    const QString expectedPath = QStringLiteral("media/originals/shot-assets/%1.%2")
                                     .arg(asset.id, normalizedFormat);
    const bool validRights = asset.rightsStatus == QStringLiteral("unknown")
                             || asset.rightsStatus == QStringLiteral("pending")
                             || asset.rightsStatus == QStringLiteral("authorized")
                             || asset.rightsStatus == QStringLiteral("restricted")
                             || asset.rightsStatus == QStringLiteral("unusable");
    if (QUuid::fromString(asset.id).isNull()
        || !isShotMediaType(asset.mediaType)
        || !supportedFormats(asset.mediaType).contains(normalizedFormat)
        || asset.sourceName.trimmed().isEmpty() || asset.sourceName.size() > 512
        || (asset.relativePath != expectedPath
            && !(asset.mediaType == QStringLiteral("audio")
                && (asset.relativePath == QStringLiteral("media/originals/dialogue-audio/%1.%2").arg(asset.id, normalizedFormat)
                    || asset.relativePath == QStringLiteral("media/originals/sound-audio/%1.%2").arg(asset.id, normalizedFormat))))
        || asset.sha256.size() != 64
        || !std::all_of(asset.sha256.cbegin(), asset.sha256.cend(), [](QChar value) {
               return (value >= QLatin1Char('0') && value <= QLatin1Char('9'))
                      || (value >= QLatin1Char('a') && value <= QLatin1Char('f'));
           })
        || asset.fileSize <= 0 || asset.fileSize > maximumAssetSize
        || (asset.sourceType != QStringLiteral("imported")
            && asset.sourceType != QStringLiteral("generated"))
        || !validRights || asset.createdAt.isEmpty()) {
        assignError(error, QStringLiteral("镜头媒体素材记录无效。"));
        return false;
    }
    return true;
}

QString shotMediaAssetFile(const QString& projectRoot, const MediaAssetDraft& asset)
{
    QString error;
    if (!validateMediaAsset(asset, &error)) {
        return {};
    }
    const QString path = QDir(projectRoot).filePath(asset.relativePath);
    const QFileInfo info(path);
    if (!info.exists() || !info.isFile() || info.size() != asset.fileSize) {
        return {};
    }
    return path;
}

bool storeShotMediaAsset(const QString& projectRoot,
                         const QString& sourcePath,
                         const QString& mediaType,
                         MediaAssetDraft* asset,
                         QString* error)
{
    if (asset == nullptr || !isShotMediaType(mediaType)) {
        assignError(error, QStringLiteral("媒体类型无效。"));
        return false;
    }

    const QFileInfo sourceInfo(sourcePath);
    const QString format = sourceInfo.suffix().toLower();
    if (!sourceInfo.exists() || !sourceInfo.isFile() || sourceInfo.isSymLink()
        || !supportedFormats(mediaType).contains(format)) {
        assignError(error, QStringLiteral("所选文件不存在，或扩展名不属于该媒体类型的支持范围。"));
        return false;
    }
    if (sourceInfo.size() <= 0 || sourceInfo.size() > maximumAssetSize) {
        assignError(error, QStringLiteral("媒体文件为空或超过 20 GiB 的单文件导入上限。"));
        return false;
    }

    QFile source(sourcePath);
    if (!source.open(QIODevice::ReadOnly)) {
        assignError(error, QStringLiteral("无法读取所选媒体文件：") + source.errorString());
        return false;
    }

    MediaAssetDraft stored;
    stored.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    stored.mediaType = mediaType;
    stored.sourceName = sourceInfo.fileName();
    stored.format = format;
    stored.fileSize = sourceInfo.size();
    stored.relativePath = QStringLiteral("media/originals/shot-assets/%1.%2")
                              .arg(stored.id, format);
    stored.createdAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);

    const QString assetDirectory = QDir(projectRoot).filePath(
        QStringLiteral("media/originals/shot-assets"));
    if (!QDir().mkpath(assetDirectory)) {
        assignError(error, QStringLiteral("无法创建作品媒体素材目录。"));
        return false;
    }

    QSaveFile destination(QDir(projectRoot).filePath(stored.relativePath));
    if (!destination.open(QIODevice::WriteOnly)) {
        assignError(error, QStringLiteral("无法写入作品媒体素材：") + destination.errorString());
        return false;
    }

    QCryptographicHash hash(QCryptographicHash::Sha256);
    qint64 copiedBytes = 0;
    while (!source.atEnd()) {
        const QByteArray chunk = source.read(hashChunkSize);
        if (chunk.isEmpty() && source.error() != QFileDevice::NoError) {
            destination.cancelWriting();
            assignError(error, QStringLiteral("读取媒体文件时发生错误：") + source.errorString());
            return false;
        }
        if (chunk.isEmpty()) {
            break;
        }
        if (destination.write(chunk) != chunk.size()) {
            destination.cancelWriting();
            assignError(error, QStringLiteral("复制媒体文件时发生读写错误。"));
            return false;
        }
        hash.addData(chunk);
        copiedBytes += chunk.size();
    }
    if (copiedBytes != stored.fileSize || !destination.commit()) {
        destination.cancelWriting();
        QFile::remove(destination.fileName());
        assignError(error, QStringLiteral("媒体文件在复制期间发生变化，或无法安全提交副本。"));
        return false;
    }

    stored.sha256 = QString::fromLatin1(hash.result().toHex());
    if (!validateMediaAsset(stored, error)) {
        QFile::remove(QDir(projectRoot).filePath(stored.relativePath));
        return false;
    }
    *asset = stored;
    if (!preserveTrustDerivation(sourcePath, destination.fileName(), stored.sha256, error)) {
        QFile::remove(destination.fileName()); return false;
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

} // namespace sceneforge::project
