#include "mediaextractworker.h"
#include "mediaworkerclient.h"
#include "decodedmediaprobeclient.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSize>
#include <QDataStream>
#include <QUuid>
#include <QJsonDocument>

namespace sceneforge::media {
namespace {
bool fail(QString* error, const QString& message) { if (error) *error = message; return false; }
bool hashFile(const QString& path, qint64 maximumBytes, QString* digest, qint64* length, QString* error)
{
    QFile file(path); QCryptographicHash hash(QCryptographicHash::Sha256); qint64 total = 0;
    if (!file.open(QIODevice::ReadOnly) || file.size() <= 0 || file.size() > maximumBytes)
        return fail(error, QStringLiteral("提取结果文件缺失、为空或超出空间限额。"));
    const auto expected = file.size();
    while (!file.atEnd()) {
        const auto bytes = file.read(1024 * 1024);
        if (bytes.isEmpty() || bytes.size() > expected - total) return fail(error, QStringLiteral("提取结果摘要读取失败。"));
        total += bytes.size(); hash.addData(bytes);
    }
    if (total != expected || file.size() != expected) return fail(error, QStringLiteral("提取结果在核验期间发生变化。"));
    *digest = QString::fromLatin1(hash.result().toHex()); *length = total; return true;
}
bool validPng(const QString& path, QSize expected)
{
    QFile file(path); if (!file.open(QIODevice::ReadOnly)) return false;
    const auto bytes = file.read(33);
    if (bytes.size() < 24 || QByteArrayView(bytes).first(8) != QByteArrayView("\x89PNG\r\n\x1a\n", 8)
        || QByteArrayView(bytes).mid(12, 4) != QByteArrayView("IHDR", 4)) return false;
    const auto width = (quint32(quint8(bytes[16])) << 24) | (quint32(quint8(bytes[17])) << 16)
        | (quint32(quint8(bytes[18])) << 8) | quint32(quint8(bytes[19]));
    const auto height = (quint32(quint8(bytes[20])) << 24) | (quint32(quint8(bytes[21])) << 16)
        | (quint32(quint8(bytes[22])) << 8) | quint32(quint8(bytes[23]));
    return QSize(int(width), int(height)) == expected;
}
}
QString MediaExtractionArtifact::path() const
{ return m_directory ? m_directory->filePath(m_fileName) : QString{}; }
bool MediaExtractionArtifact::prepareFrame(const QString& worker, const DecodedProbeRequest& request,
    const DecodedStreamProbe& expected, qint64 frameIndex, const std::atomic_bool& cancelled, QString* error)
{
    if (error) error->clear();
    if (m_directory || expected.mediaType != "video" || frameIndex < 0 || frameIndex >= expected.frameCount)
        return fail(error, QStringLiteral("请选择未使用的提取任务及有效视频帧。"));
    auto directory = std::make_unique<platform::MediaTemporaryDirectory>("media-extract");
    if (!directory->isValid()) return fail(error, QStringLiteral("无法创建独立画面提取目录。"));
    auto object = mediaWorkerRequest(request); object["expectedProbe"] = decodedProbeJson(expected);
    object["frameIndex"] = frameIndex; object["maximumBytes"] = 512LL * 1024 * 1024;
    const auto requestPath = directory->filePath("request.json");
    if (!writeMediaWorkerRequest(requestPath, object, error)) return false;
    QJsonObject response;
    if (!runMediaWorker(worker, requestPath, {"--extract-frame"}, request.timeoutMilliseconds, cancelled, &response, error)) return false;
    const auto receipt = response["frame"].toObject(); DecodedStreamProbe actual; QString digest; qint64 size = 0;
    if (receipt.size() != 7 || !readDecodedProbe(receipt["source"].toObject(), &actual, error)
        || decodedProbeJson(actual) != decodedProbeJson(expected) || receipt["frameIndex"] != QJsonValue(frameIndex)
        || receipt["width"] != QJsonValue(expected.width) || receipt["height"] != QJsonValue(expected.height)
        || receipt["format"] != QJsonValue("png-rgba") || !receipt["sha256"].isString()
        || !receipt["fileSize"].isDouble() || receipt["fileSize"].toInteger() <= 0
        || !hashFile(directory->filePath("frame.png"), 512LL * 1024 * 1024, &digest, &size, error)
        || digest != receipt["sha256"].toString() || size != receipt["fileSize"].toInteger())
        return fail(error, QStringLiteral("提取画面回执与文件摘要不符，未采用结果。"));
    if (!validPng(directory->filePath("frame.png"), QSize(expected.width, expected.height)))
        return fail(error, QStringLiteral("提取画面无法作为完整 PNG 独立读取。"));
    m_directory = std::move(directory); m_fileName = "frame.png"; m_sha256 = digest; m_fileSize = size; m_kind = "frame-png";
    return true;
}
bool MediaExtractionArtifact::prepareAudio(const QString& worker, const DecodedProbeRequest& request,
    const DecodedStreamProbe& expected, const std::atomic_bool& cancelled, QString* error)
{
    if (error) error->clear();
    if (m_directory || expected.mediaType != "audio" || !expected.timestampsKnown || !expected.continuous || !expected.endKnown
        || expected.sampleRate < 8000 || expected.sampleRate > 96000 || expected.channels < 1 || expected.channels > 2)
        return fail(error, QStringLiteral("声音提取仅支持已核验连续、起止已知的 8–96 kHz 单／双声道流。"));
    auto directory = std::make_unique<platform::MediaTemporaryDirectory>("media-extract");
    if (!directory->isValid()) return fail(error, QStringLiteral("无法创建独立声音提取目录。"));
    auto object = mediaWorkerRequest(request); object["expectedProbe"] = decodedProbeJson(expected);
    object["maximumBytes"] = 1024LL * 1024 * 1024;
    const auto requestPath = directory->filePath("request.json");
    if (!writeMediaWorkerRequest(requestPath, object, error)) return false;
    QJsonObject response;
    if (!runMediaWorker(worker, requestPath, {"--extract-audio"}, request.timeoutMilliseconds, cancelled, &response, error)) return false;
    const auto receipt = response["audio"].toObject(); DecodedStreamProbe actual; QString digest; qint64 size = 0;
    if (receipt.size() != 3 || !readDecodedProbe(receipt["source"].toObject(), &actual, error)
        || decodedProbeJson(actual) != decodedProbeJson(expected) || !receipt["sha256"].isString()
        || !receipt["fileSize"].isDouble() || receipt["fileSize"].toInteger() <= 44
        || !hashFile(directory->filePath("audio.wav"), 1024LL * 1024 * 1024, &digest, &size, error)
        || digest != receipt["sha256"].toString() || size != receipt["fileSize"].toInteger())
        return fail(error, QStringLiteral("提取声音回执与文件摘要不符，未采用结果。"));
    m_directory = std::move(directory); m_fileName = "audio.wav"; m_sha256 = digest; m_fileSize = size; m_kind = "audio-float-wav";
    return true;
}
bool publishMediaExtraction(const MediaExtractionArtifact& artifact, const QString& destination,
    qint64 maximumBytes, const QJsonObject& provenance, const std::atomic_bool& cancelled, QString* error)
{
    if (error) error->clear();
    const auto source = QFileInfo(artifact.path()); const QFileInfo target(destination);
    const auto directory = target.dir();
    if (artifact.path().isEmpty() || artifact.sha256().size() != 64 || artifact.fileSize() <= 0
        || artifact.fileSize() > maximumBytes || !source.isFile() || source.isSymLink() || source.isJunction()
        || !target.isAbsolute() || target.exists() || target.isSymLink() || target.isJunction()
        || QFileInfo::exists(directory.filePath(target.completeBaseName() + QStringLiteral(".sceneforge.json")))
        || !directory.exists() || directory.absolutePath().compare(directory.canonicalPath(), Qt::CaseInsensitive) != 0
        || target.fileName().isEmpty() || provenance.isEmpty()) return fail(error, QStringLiteral("提取目标须是本机目录中的新文件，并附带来源登记；不会覆盖已有文件。"));
    const auto temporaryPath = directory.filePath(".sceneforge-" + QUuid::createUuid().toString(QUuid::WithoutBraces) + ".part");
    QFile input(artifact.path()), temporary(temporaryPath);
    if (!input.open(QIODevice::ReadOnly) || !temporary.open(QIODevice::WriteOnly | QIODevice::NewOnly))
        return fail(error, QStringLiteral("无法建立目标目录中的独占发布暂存文件。"));
    QCryptographicHash hash(QCryptographicHash::Sha256); qint64 total = 0; bool owned = true;
    const auto cleanup = [&] { input.close(); temporary.close(); if (owned) QFile::remove(temporaryPath); };
    while (!input.atEnd()) {
        if (cancelled.load()) { cleanup(); return fail(error, QStringLiteral("发布已取消，未保留部分文件。")); }
        const auto bytes = input.read(1024 * 1024);
        if (bytes.isEmpty() || bytes.size() > artifact.fileSize() - total || temporary.write(bytes) != bytes.size()) {
            cleanup(); return fail(error, QStringLiteral("发布文件写入失败，未采用部分结果。"));
        }
        total += bytes.size(); hash.addData(bytes);
    }
    if (total != artifact.fileSize() || QString::fromLatin1(hash.result().toHex()) != artifact.sha256()
        || !temporary.flush() || cancelled.load()) { cleanup(); return fail(error, QStringLiteral("发布前摘要、长度或取消状态核验失败。")); }
    input.close(); temporary.close();
    if (QFileInfo::exists(destination) || QFileInfo(destination).isSymLink() || QFileInfo(destination).isJunction()
        || !temporary.rename(destination)) { cleanup(); return fail(error, QStringLiteral("目标已出现或无法原子发布；原文件保持不变。")); }
    owned = false;
    const auto manifestPath = directory.filePath(target.completeBaseName() + QStringLiteral(".sceneforge.json"));
    QJsonObject manifest = provenance;
    manifest.insert(QStringLiteral("formatVersion"), 1);
    manifest.insert(QStringLiteral("outputKind"), artifact.kind());
    manifest.insert(QStringLiteral("outputSha256"), artifact.sha256());
    manifest.insert(QStringLiteral("outputFileSize"), artifact.fileSize());
    manifest.insert(QStringLiteral("outputName"), target.fileName());
    const auto manifestBytes = QJsonDocument(manifest).toJson(QJsonDocument::Indented);
    const auto manifestTemporary = manifestPath + QStringLiteral(".part");
    QFile manifestFile(manifestTemporary);
    if (manifestBytes.size() > 32768 || !manifestFile.open(QIODevice::WriteOnly | QIODevice::NewOnly)
        || manifestFile.write(manifestBytes) != manifestBytes.size() || !manifestFile.flush()) {
        manifestFile.close(); QFile::remove(manifestTemporary); QFile::remove(destination);
        return fail(error, QStringLiteral("来源登记写入失败，已清理本次提取文件。"));
    }
    manifestFile.close();
    if (QFileInfo::exists(manifestPath) || !QFile::rename(manifestTemporary, manifestPath)) {
        QFile::remove(manifestTemporary); QFile::remove(destination);
        return fail(error, QStringLiteral("来源登记目标已出现或无法发布，已清理本次提取文件。"));
    }
    return true;
}
} // namespace sceneforge::media
