#include "sequencemixfile.h"
#include "sequencemixrender.h"
namespace sceneforge::media {
QString SequenceMixFile::path() const
{ return m_directory ? m_directory->filePath("preview.pcm") : QString{}; }
bool SequenceMixFile::verifySources(const std::atomic_bool& cancelled, QString* error) const
{
    if (!m_session) { if (error) *error = QStringLiteral("序列试听副本尚未就绪。"); return false; }
    return m_session->verifySources(cancelled, error);
}
bool SequenceMixFile::prepare(std::shared_ptr<const SequenceMediaSession> session, qint64 firstSample, qint64 endSample,
    std::shared_ptr<std::atomic_bool> cancelled, QString* error, qint64 maximumBytes,
    const std::function<void(qint64, qint64)>& progress)
{
    if (error) error->clear();
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    if (m_directory) return fail(QStringLiteral("序列试听副本已完成，请为新范围创建独立任务。"));
    if (!session || !session->isPrepared() || !cancelled || firstSample < 0 || endSample <= firstSample
        || maximumBytes <= 0 || maximumBytes > 2LL * 1024 * 1024 * 1024
        || endSample - firstSample > maximumBytes / (session->plan()->sequence.channels * 2))
        return fail(QStringLiteral("序列试听范围或输出空间限额无效。"));
    if (!session->verifySources(*cancelled, error)) return false;
    SequenceRenderSnapshot snapshot;
    if (!makeSequenceRenderSnapshot(*session, &snapshot, error)) return false;
    auto directory = std::make_unique<platform::MediaTemporaryDirectory>("sound-mix");
    if (!directory->isValid()) return fail(QStringLiteral("无法建立序列试听临时目录。"));
    SequenceMixReceipt receipt;
    if (!writeSequenceMixPreview(snapshot, firstSample, endSample, directory->filePath("preview.pcm"), cancelled,
        &receipt, error, maximumBytes, progress) || !session->verifySources(*cancelled, error)) return false;
    const auto channels = snapshot.sequence.channels;
    m_format = {channels, 48000, 16, channels * 2, receipt.sampleCount, 0, receipt.byteCount};
    m_firstSample = firstSample; m_conversion.clippedSamples = receipt.clippedSamples; m_peak = receipt.peak;
    m_session = std::move(session); m_directory = std::move(directory);
    return true;
}
} // 命名空间 sceneforge::media
