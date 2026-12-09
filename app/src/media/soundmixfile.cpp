#include "soundmixfile.h"
#include "../project/audioclip.h"
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonObject>

namespace sceneforge::media {
SoundMixFile::SoundMixFile() : m_directory(QStringLiteral("sound-mix")) {}
bool SoundMixFile::prepare(const QString& root, const QVariantMap& plan, qint64 firstFrame, qint64 endFrame,
    const std::atomic_bool& cancelled, const std::function<void()>& progress)
{
    m_path.clear(); m_sources.clear(); m_analysis = {};
    const auto stop = [&] { m_analysis.cancelled = cancelled.load(); return m_analysis.cancelled; };
    if (stop()) return false;
    const auto values = plan.value("sources").toList();
    if (!plan.value("ready").toBool() || values.isEmpty() || values.size() > 64 || !m_directory.isValid()) {
        m_analysis.error = QStringLiteral("混音清单未就绪或无法建立临时混音目录。"); return false;
    }
    QList<PcmMixSource> sources;
    QList<project::AudioClipDraft> clips;
    for (const auto& value : values) {
        const auto source = value.toMap(); project::AudioClipDraft clip;
        if (!project::decodeAudioClip(source.value("clip").toMap(), &clip, &m_analysis.error)) return false;
        if (clip.firstFrame < 0 || clip.endFrame <= clip.firstFrame || clip.endFrame > clip.format.frameCount) {
            m_analysis.error = QStringLiteral("混音片段超出原录音范围。"); return false;
        }
        sources.append({clip.format, clip.endFrame - clip.firstFrame, source.value("startMilliseconds").toLongLong(),
            source.value("gain").toDouble(), false, source.value("dialogue").toBool(), source.value("duckForDialogue").toBool(),
            [](qint64, qint64, QString*) { return QByteArray{}; }});
        clips.append(clip);
    }
    const auto totalFrames = pcmMixDurationFrames(sources, &m_analysis.error);
    if (totalFrames <= 0) return false;
    if (firstFrame < 0 || endFrame <= firstFrame || endFrame > totalFrames || endFrame - firstFrame > maximumMixOutputBytes / 4) {
        m_analysis.error = QStringLiteral("试听起止范围无效，单次混音输出最多 2 GiB，请缩小区间。"); return false;
    }
    struct Prepared { QVariantMap asset; std::shared_ptr<AudioDecodeSnapshot> snapshot; std::shared_ptr<QFile> file; };
    QHash<QString, Prepared> prepared;
    qint64 originalBytes = 0, decodedBytes = 0;
    for (qsizetype index = 0; index < values.size(); ++index) {
        if (stop()) return false;
        if (progress) progress();
        const auto asset = values[index].toMap().value("asset").toMap();
        const auto id = asset.value("id").toString(); const auto& clip = clips[index];
        if (id.isEmpty() || id != clip.assetId) { m_analysis.error = QStringLiteral("混音原件缺少稳定身份，或与候选引用不一致。"); return false; }
        if (!prepared.contains(id)) {
            const auto size = asset.value("fileSize").toLongLong();
            const auto pcmBytes = clip.format.frameCount * clip.format.frameBytes;
            if (size <= 0 || size > 512LL * 1024 * 1024 || pcmBytes <= 0 || pcmBytes > 512LL * 1024 * 1024
                || originalBytes + size > maximumMixPreparedBytes || decodedBytes + pcmBytes > maximumMixPreparedBytes) {
                m_analysis.error = QStringLiteral("本次混音的不同原件或解码数据合计超过 2 GiB，请缩小范围。"); return false;
            }
            originalBytes += size; decodedBytes += pcmBytes;
            auto snapshot = std::make_shared<AudioDecodeSnapshot>();
            if (!snapshot->prepare(root, asset, cancelled, &m_analysis.error)) { stop(); return false; }
            auto file = std::make_shared<QFile>(snapshot->pcmPath());
            if (!file->open(QIODevice::ReadOnly)) { m_analysis.error = QStringLiteral("无法打开混音输入副本。"); return false; }
            prepared.insert(id, {asset, snapshot, file}); m_sources.append(snapshot);
        }
        const auto stored = prepared.value(id);
        if (QJsonObject::fromVariantMap(stored.asset) != QJsonObject::fromVariantMap(asset) || stored.snapshot->format() != clip.format) {
            m_analysis.error = QStringLiteral("混音原件身份或解码格式与登记内容不一致。"); return false;
        }
        sources[index].readFrames = [file = stored.file, clip](qint64 begin, qint64 end, QString* error) {
            if (begin < 0 || end <= begin || end > clip.endFrame - clip.firstFrame
                || !file->seek(clip.format.dataOffset + (clip.firstFrame + begin) * clip.format.frameBytes)) {
                *error = QStringLiteral("无法定位混音输入片段。"); return QByteArray{};
            }
            const auto bytes = file->read((end - begin) * clip.format.frameBytes);
            if (bytes.size() != (end - begin) * clip.format.frameBytes || file->error() != QFileDevice::NoError) {
                *error = QStringLiteral("混音输入副本读取不完整。"); return QByteArray{};
            }
            return bytes;
        };
    }
    QFile output(m_directory.filePath(QStringLiteral("preview.pcm")));
    if (!output.open(QIODevice::WriteOnly | QIODevice::NewOnly)) { m_analysis.error = QStringLiteral("无法建立混音输出副本。"); return false; }
    QElapsedTimer lastProgress; lastProgress.start();
    m_analysis = renderPcmMixBlocks(sources, firstFrame, endFrame, [&](const QByteArray& bytes, QString* error) {
        if (output.write(bytes) != bytes.size()) { *error = QStringLiteral("混音写入失败，请检查临时目录的可用空间。"); return false; }
        if (lastProgress.elapsed() >= 500) { if (progress) progress(); lastProgress.restart(); }
        return true;
    }, cancelled, .25, 20, 4800, true);
    if (!m_analysis.success) return false;
    if (stop() || output.size() != m_analysis.format.dataBytes || !output.flush()) {
        m_analysis.success = false; m_analysis.error = QStringLiteral("混音已取消或输出未完整保存。"); return false;
    }
    output.close();
    if (!verifySources(cancelled, &m_analysis.error, progress)) { m_analysis.success = false; stop(); return false; }
    m_path = output.fileName(); return true;
}
bool SoundMixFile::verifySources(const std::atomic_bool& cancelled, QString* error, const std::function<void()>& progress) const
{
    for (const auto& source : m_sources) {
        if (cancelled.load()) return false;
        if (progress) progress();
        if (!source->verifySource(cancelled, error)) return false;
    }
    return !cancelled.load();
}
} // 命名空间 sceneforge::media
