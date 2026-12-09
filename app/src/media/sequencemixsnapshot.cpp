#include "sequencemixsnapshot.h"
#include "mediaworkerclient.h"
#include "sequencemulticamview.h"
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <exception>

namespace sceneforge::media {
namespace {
bool verifyOutput(const QString& path, const SequenceMixReceipt& receipt, const std::atomic_bool& cancelled,
    const QElapsedTimer& clock, int timeoutMilliseconds, QString* error)
{
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    if (!platform::isMediaTemporaryFile(path, "sequence-render")) return fail(QStringLiteral("序列试听文件已丢失或位置已变化。"));
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() != receipt.byteCount) return fail(QStringLiteral("序列试听文件长度与回执不符。"));
    QCryptographicHash hash(QCryptographicHash::Sha256); qint64 read = 0;
    while (!file.atEnd()) {
        if (cancelled.load() || clock.elapsed() >= timeoutMilliseconds) return fail(QStringLiteral("序列试听校验已取消或超时。"));
        const auto bytes = file.read(1024 * 1024);
        if (bytes.isEmpty() || bytes.size() > receipt.byteCount - read) return fail(QStringLiteral("序列试听文件读取失败或超出登记长度。"));
        read += bytes.size(); hash.addData(bytes);
    }
    if (read != receipt.byteCount || QString::fromLatin1(hash.result().toHex()) != receipt.sha256)
        return fail(QStringLiteral("序列试听文件摘要与回执不符。"));
    return true;
}
}
QString SequenceMixSnapshot::path() const
{ return m_directory ? m_directory->filePath("preview.pcm") : QString{}; }
WaveAudioInfo SequenceMixSnapshot::format() const
{
    if (!m_directory || !m_session) return {};
    const auto channels = m_session->plan()->sequence.channels;
    return {channels, 48000, 16, channels * 2, m_receipt.sampleCount, 0, m_receipt.byteCount};
}
bool SequenceMixSnapshot::matchesContext(const project::ProjectInfo& project, const project::ProjectDraft& draft) const
{ return m_session && m_session->matchesContext(project, draft); }
bool SequenceMixSnapshot::verifySources(const std::atomic_bool& cancelled, QString* error, int timeoutMilliseconds) const
{
    if (!m_session) { if (error) *error = QStringLiteral("序列试听副本尚未就绪。"); return false; }
    if (timeoutMilliseconds <= 0 || timeoutMilliseconds > maximumMediaWorkerTimeoutMilliseconds) {
        if (error) *error = QStringLiteral("序列试听校验期限无效。");
        return false;
    }
    QElapsedTimer clock; clock.start();
    SequenceRenderSnapshot snapshot;
    return verifyOutput(path(), m_receipt, cancelled, clock, timeoutMilliseconds, error)
        && makeSequenceRenderSnapshot(*m_session, &snapshot, error) && verifySequenceRenderSources(snapshot, cancelled, error)
        && m_session->verifySources(cancelled, error);
}
bool SequenceMixSnapshot::prepare(const QString& workerPath, std::shared_ptr<const SequenceMediaSession> session,
    qint64 firstSample, qint64 endSample, const std::atomic_bool& cancelled, QString* error, int timeoutMilliseconds, qint64 maximumBytes,
    const QString& multicamGroupId, bool bypassAudioEffects)
{
    if (error) error->clear();
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    if (m_directory || !session || !session->isPrepared() || timeoutMilliseconds <= 0
        || timeoutMilliseconds > maximumMediaWorkerTimeoutMilliseconds)
        return fail(QStringLiteral("序列试听会话状态或期限无效。"));
    QElapsedTimer clock; clock.start();
    try {
        if (!session->verifySources(cancelled, error)) return false;
        SequenceRenderRequest request; request.firstSample = firstSample; request.endSample = endSample; request.maximumBytes = maximumBytes;
        if (!makeSequenceRenderSnapshot(*session, &request.snapshot, error)) return false;
        if (bypassAudioEffects) for (auto& track : request.snapshot.sequence.audioTracks)
            for (auto& effect : track.effects) effect.enabled = false;
        if (!multicamGroupId.isEmpty() && !isolateSequenceMulticamAudio(&request.snapshot, multicamGroupId, firstSample, endSample, error)) return false;
        QByteArray bytes;
        if (!encodeSequenceRenderRequest(request, &bytes, error)) return false;
        auto directory = std::make_unique<platform::MediaTemporaryDirectory>("sequence-render");
        if (!directory->isValid()) return fail(QStringLiteral("无法建立序列渲染任务目录。"));
        QFile file(directory->filePath("request.json"));
        if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly) || file.write(bytes) != bytes.size() || !file.flush())
            return fail(QStringLiteral("序列渲染请求写入失败。"));
        file.close();
        if (cancelled.load() || clock.elapsed() >= timeoutMilliseconds) return fail(QStringLiteral("序列试听准备已取消或超时。"));
        const auto isolated = isolatedMediaWorkerEnvironment(workerPath); QJsonObject response;
        if (!runMediaWorker(workerPath, file.fileName(), {}, timeoutMilliseconds - int(clock.elapsed()), cancelled, &response, error, &isolated)) return false;
        SequenceMixReceipt receipt;
        if (!response["mix"].isObject() || !readSequenceMixReceipt(response["mix"].toObject(), request,
            QCryptographicHash::hash(bytes, QCryptographicHash::Sha256), &receipt, error)) return fail(QStringLiteral("序列试听返回了不一致的渲染回执。"));
        if (!verifyOutput(directory->filePath("preview.pcm"), receipt, cancelled, clock, timeoutMilliseconds, error)
            || !verifySequenceRenderSources(request.snapshot, cancelled, error)
            || !session->verifySources(cancelled, error)) return false;
        if (cancelled.load() || clock.elapsed() >= timeoutMilliseconds) return fail(QStringLiteral("序列试听复核已取消或超时。"));
        m_directory = std::move(directory); m_session = std::move(session); m_receipt = receipt; return true;
    } catch (const std::exception&) { return fail(QStringLiteral("序列试听任务异常，未发布部分结果。")); }
}
} // 命名空间 sceneforge::media
