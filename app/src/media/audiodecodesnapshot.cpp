#include "audiodecodesnapshot.h"
#include "waveassetio.h"
#include "pcmsample.h"
#include "../platform/nativeaudiodecoder.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>

namespace sceneforge::media {
AudioDecodeSnapshot::AudioDecodeSnapshot()
    : m_directory(QStringLiteral("audio-decode")) {}

bool AudioDecodeSnapshot::prepare(const QString& root, const QVariantMap& asset,
    const std::atomic_bool& cancelled, QString* error)
{
    m_root = root; m_asset = asset; m_pcmPath.clear();
    m_sourcePath = safeWaveAssetFile(root, asset.value("relativePath").toString());
    const auto size = asset.value("fileSize").toLongLong();
    const auto extension = QFileInfo(m_sourcePath).suffix().toLower();
    if (m_sourcePath.isEmpty() || size <= 0 || size > 512LL * 1024 * 1024
        || !QStringList{"wav", "mp3", "m4a", "aac"}.contains(extension) || !m_directory.isValid()) {
        *error = QStringLiteral("声音原件路径、大小、格式无效，或无法创建临时试听目录。"); return false;
    }
    if (cancelled.load()) return false;
    QFile source(m_sourcePath);
    const auto snapshotPath = m_directory.filePath(QStringLiteral("original.") + extension);
    QFile snapshot(snapshotPath);
    if (!source.open(QIODevice::ReadOnly) || source.size() != size || !snapshot.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        *error = QStringLiteral("无法读取声音原件或创建试听副本，文件长度可能已变化。"); return false;
    }
    QCryptographicHash hash(QCryptographicHash::Sha256); qint64 copied = 0;
    while (!source.atEnd()) {
        if (cancelled.load()) return false;
        const auto block = source.read(256 * 1024);
        if (block.isEmpty() || copied + block.size() > size || snapshot.write(block) != block.size()) {
            *error = QStringLiteral("声音读取不完整或临时副本写入失败。"); return false;
        }
        copied += block.size(); hash.addData(block);
    }
    if (copied != size || QString::fromLatin1(hash.result().toHex()) != asset.value("sha256").toString() || !snapshot.flush()) {
        *error = QStringLiteral("声音内容与登记原件不一致，或临时副本无法保存。"); return false;
    }
    snapshot.close(); source.close();
    if (cancelled.load()) return false;
    if (extension == "wav") {
        m_pcmPath = snapshotPath;
        return probeWaveAudio(m_pcmPath, &m_format, error) && validateWaveSamples(m_pcmPath, m_format, cancelled, error);
    }
    m_pcmPath = m_directory.filePath(QStringLiteral("decoded.wav"));
    const auto decoded = platform::decodeNativeAudio(snapshotPath, m_pcmPath, cancelled);
    if (!decoded.success) { *error = decoded.error; m_pcmPath.clear(); return false; }
    m_format = decoded.format;
    return true;
}

bool AudioDecodeSnapshot::verifySource(const std::atomic_bool& cancelled, QString* error) const
{
    if (m_sourcePath.isEmpty() || safeWaveAssetFile(m_root, m_asset.value("relativePath").toString()) != m_sourcePath) {
        *error = QStringLiteral("试听期间声音原件路径变化，请重新导入。"); return false;
    }
    return verifyWaveAssetDigest(m_sourcePath, m_asset.value("sha256").toString(), m_asset.value("fileSize").toLongLong(), cancelled, error);
}
}
