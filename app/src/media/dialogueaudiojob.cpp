#include "dialogueaudiojob.h"
#include "audiodecodesnapshot.h"
#include "waveassetio.h"
#include "pcmsample.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QUuid>

namespace sceneforge::media {


static DialogueAudioJobResult importWave(const QString& root, const QString& sourcePath, const std::atomic_bool& cancelled, bool sound)
{
    DialogueAudioJobResult result;
    const QFileInfo sourceInfo(sourcePath);
    if (cancelled.load()) return result;
    const auto extension = sourceInfo.suffix().toLower();
    if (!QStringList{"wav", "mp3", "m4a", "aac"}.contains(extension) || !sourceInfo.isFile() || sourceInfo.isSymLink()
        || sourceInfo.size() <= 0 || sourceInfo.size() > 512LL * 1024 * 1024 || sourceInfo.fileName().size() > 512
        || (extension == "wav" && !probeWaveAudio(sourcePath, &result.format, &result.error))) {
        if (result.error.isEmpty()) result.error = QStringLiteral("请选择不超过 512 MiB 的 PCM WAV、MP3 或 AAC/M4A 本机音频。");
        return result;
    }
    if (cancelled.load()) return result;
    const auto relativeDirectory = sound ? QStringLiteral("media/originals/sound-audio") : QStringLiteral("media/originals/dialogue-audio");
    const auto directory = QDir(root).filePath(relativeDirectory);
    if (!QDir().mkpath(directory)) { result.error = QStringLiteral("无法创建作品录音目录。"); return result; }
    project::MediaAssetDraft asset;
    asset.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    asset.mediaType = QStringLiteral("audio"); asset.format = extension;
    asset.sourceName = sourceInfo.fileName(); asset.fileSize = sourceInfo.size();
    asset.relativePath = relativeDirectory + QLatin1Char('/') + asset.id + QLatin1Char('.') + extension;
    asset.createdAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    const auto target = safeWaveAssetFile(root, asset.relativePath);
    if (target.isEmpty()) { result.error = QStringLiteral("作品录音目录包含链接或不安全位置。"); return result; }
    QFile source(sourcePath);
    QSaveFile output(target);
    if (!source.open(QIODevice::ReadOnly) || !output.open(QIODevice::WriteOnly)) {
        result.error = QStringLiteral("无法读取录音或写入作品副本。"); return result;
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    qint64 copied = 0;
    while (!source.atEnd()) {
        if (cancelled.load()) return result;
        const auto bytes = source.read(1024 * 1024);
        if (bytes.isEmpty() || copied + bytes.size() > asset.fileSize || output.write(bytes) != bytes.size()) {
            result.error = QStringLiteral("复制录音时读取/写入失败，原件保持不变。"); return result;
        }
        hash.addData(bytes); copied += bytes.size();
    }
    if (copied != asset.fileSize || sourceInfo.lastModified() != QFileInfo(sourcePath).lastModified()
        || safeWaveAssetFile(root, asset.relativePath) != target || cancelled.load()) {
        result.error = QStringLiteral("录音或目标目录在复制期间变化，未保存候选。"); return result;
    }
    if (!output.commit()) { result.error = QStringLiteral("无法完成录音副本写入。"); return result; }
    asset.sha256 = QString::fromLatin1(hash.result().toHex());
    result.asset = asset;
    WaveAudioInfo stored;
    bool valid = false;
    if (extension == "wav") valid = probeWaveAudio(target, &stored, &result.error) && stored == result.format
        && validateWaveSamples(target, stored, cancelled, &result.error);
    else {
        AudioDecodeSnapshot decoded;
        valid = decoded.prepare(root, {{"relativePath", asset.relativePath}, {"fileSize", asset.fileSize}, {"sha256", asset.sha256}}, cancelled, &result.error)
            && decoded.verifySource(cancelled, &result.error);
        if (valid) result.format = decoded.format();
    }
    if (!valid || cancelled.load()) {
        removeUnregisteredRecording(root, asset);
        if (result.error.isEmpty() && !cancelled.load()) result.error = QStringLiteral("录音副本格式与原件不一致。");
        return result;
    }
    result.success = true;
    return result;
}

DialogueAudioJobResult importDialogueRecording(const QString& root, const QString& source, const std::atomic_bool& cancelled)
{ return importWave(root, source, cancelled, false); }
DialogueAudioJobResult importSoundRecording(const QString& root, const QString& source, const std::atomic_bool& cancelled)
{ return importWave(root, source, cancelled, true); }

DialogueAudioJobResult readRecordingFrames(const QString& root, const QVariantMap& asset,
    const WaveAudioInfo& expected, qint64 firstFrame, qint64 endFrame, const std::atomic_bool& cancelled)
{
    DialogueAudioJobResult result;
    const auto file = safeWaveAssetFile(root, asset.value("relativePath").toString());
    if (file.isEmpty()) { result.error = QStringLiteral("录音路径无效、缺失或包含链接。"); return result; }
    if (QFileInfo(file).suffix().compare(QStringLiteral("wav"), Qt::CaseInsensitive) != 0) {
        AudioDecodeSnapshot decoded;
        if (!decoded.prepare(root, asset, cancelled, &result.error)) return result;
        if (decoded.format() != expected) { result.error = QStringLiteral("音频解码结果与登记的采样信息不一致，请重新导入。"); return result; }
        if (cancelled.load() || !readWaveAudioFrames(decoded.pcmPath(), expected, firstFrame, endFrame, &result.pcm, &result.error)
            || !decoded.verifySource(cancelled, &result.error)) return result;
        result.format = expected; result.success = !cancelled.load(); return result;
    }
    if (!verifyWaveAssetDigest(file, asset.value("sha256").toString(), asset.value("fileSize").toLongLong(), cancelled, &result.error)
        || cancelled.load() || !readWaveAudioFrames(file, expected, firstFrame, endFrame, &result.pcm, &result.error)
        || cancelled.load() || !verifyWaveAssetDigest(file, asset.value("sha256").toString(), asset.value("fileSize").toLongLong(), cancelled, &result.error)) return result;
    // 小片段在后台完成设备格式转换；混音另从原始快照读取，不损失源采样精度。
    QByteArray converted;
    PcmConversionStats stats;
    if (!convertDevicePcm(result.pcm, expected, &converted, &stats, &result.error, &cancelled)) return result;
    result.pcm = std::move(converted);
    result.format = devicePcmFormat(expected);
    result.warning = pcmConversionWarning(expected, stats);
    result.success = !cancelled.load();
    return result;
}
bool removeUnregisteredRecording(const QString& root, const project::MediaAssetDraft& asset)
{
    if (QUuid::fromString(asset.id).isNull() || !QStringList{"wav", "mp3", "m4a", "aac"}.contains(asset.format)
        || (asset.relativePath != QStringLiteral("media/originals/dialogue-audio/%1.%2").arg(asset.id, asset.format)
        && asset.relativePath != QStringLiteral("media/originals/sound-audio/%1.%2").arg(asset.id, asset.format))) return false;
    const auto path = safeWaveAssetFile(root, asset.relativePath);
    return !path.isEmpty() && (!QFileInfo::exists(path) || QFile::remove(path));
}
} // 命名空间 sceneforge::media
