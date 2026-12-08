#include "sequencepicturesnapshot.h"
#include "mediaworkerclient.h"
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QFile>
#include <algorithm>
#include <exception>

namespace sceneforge::media {
namespace {
bool verifyOutput(const QString& path, const SequencePictureReceipt& receipt, const std::atomic_bool& cancelled,
    const QElapsedTimer& clock, int timeoutMilliseconds, QString* error)
{
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    if (!platform::isMediaTemporaryFile(path, "sequence-picture")) return fail(QStringLiteral("画面副本已丢失或位置已变化。"));
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() != receipt.byteCount) return fail(QStringLiteral("画面副本长度与回执不符。"));
    QCryptographicHash hash(QCryptographicHash::Sha256);
    const qint64 frameBytes = qint64(receipt.width) * receipt.height * 8;
    for (const auto& frameHash : receipt.frameSha256) {
        QCryptographicHash current(QCryptographicHash::Sha256); qint64 remaining = frameBytes;
        while (remaining > 0) {
            if (cancelled.load() || clock.elapsed() >= timeoutMilliseconds) return fail(QStringLiteral("画面校验已取消或超时。"));
            const auto bytes = file.read(std::min<qint64>(remaining, 1024 * 1024));
            if (bytes.isEmpty()) return fail(QStringLiteral("画面副本未能完整读取。"));
            hash.addData(bytes); current.addData(bytes); remaining -= bytes.size();
        }
        if (QString::fromLatin1(current.result().toHex()) != frameHash) return fail(QStringLiteral("画面帧摘要与回执不符。"));
    }
    if (file.pos() != receipt.byteCount || !file.atEnd() || QString::fromLatin1(hash.result().toHex()) != receipt.sha256)
        return fail(QStringLiteral("画面副本摘要与回执不符。"));
    return true;
}
}
QString SequencePictureSnapshot::path() const { return m_directory ? m_directory->filePath("frames.rgba64") : QString{}; }
bool SequencePictureSnapshot::matchesContext(const project::ProjectInfo& project, const project::ProjectDraft& draft) const
{ return m_session && m_session->matchesContext(project, draft); }
bool SequencePictureSnapshot::verifySources(const std::atomic_bool& cancelled, QString* error) const
{
    if (error) error->clear();
    if (!m_session) { if (error) *error = QStringLiteral("画面副本尚未准备。"); return false; }
    QElapsedTimer clock; clock.start(); SequenceRenderSnapshot snapshot;
    return verifyOutput(path(), m_receipt, cancelled, clock, 180000, error)
        && makeSequenceRenderSnapshot(*m_session, &snapshot, error) && verifySequenceRenderSources(snapshot, cancelled, error)
        && m_session->verifySources(cancelled, error);
}
bool SequencePictureSnapshot::readFrame(qint64 position, const std::atomic_bool& cancelled, SequenceVideoFrame* output, QString* error) const
{
    if (error) error->clear();
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    if (!m_directory || !output || position < m_receipt.firstFrame || position - m_receipt.firstFrame >= m_receipt.frameCount)
        return fail(QStringLiteral("画面副本尚未准备或定位超出范围。"));
    if (cancelled.load()) return fail(QStringLiteral("画面读取已取消。"));
    if (!platform::isMediaTemporaryFile(path(), "sequence-picture")) return fail(QStringLiteral("画面副本已丢失或位置已变化。"));
    const qint64 bytes = qint64(m_receipt.width) * m_receipt.height * 8;
    QFile file(path());
    if (!file.open(QIODevice::ReadOnly) || file.size() != m_receipt.byteCount || !file.seek((position - m_receipt.firstFrame) * bytes))
        return fail(QStringLiteral("无法定位画面副本。"));
    SequenceVideoFrame result{position, m_receipt.width, m_receipt.height, {}};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    while (result.rgba64.size() < bytes) {
        if (cancelled.load()) return fail(QStringLiteral("画面读取已取消。"));
        const auto part = file.read(std::min<qint64>(1024 * 1024, bytes - result.rgba64.size()));
        if (part.isEmpty()) return fail(QStringLiteral("画面副本读取失败。"));
        hash.addData(part); result.rgba64 += part;
    }
    if (QString::fromLatin1(hash.result().toHex()) != m_receipt.frameSha256[position - m_receipt.firstFrame])
        return fail(QStringLiteral("画面副本已变化，请重新准备预览。"));
    if (cancelled.load()) return fail(QStringLiteral("画面读取已取消。"));
    *output = std::move(result); return true;
}
bool SequencePictureSnapshot::prepare(const QString& workerPath, std::shared_ptr<const SequenceMediaSession> session,
    qint64 firstFrame, qint64 endFrame, const std::atomic_bool& cancelled, QString* error, int timeoutMilliseconds, qint64 maximumBytes, QSize displaySize,
    const SequencePictureCacheOptions& cache, const QString& multicamGroupId)
{
    if (error) error->clear();
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    if (m_directory || !session || !session->isPrepared() || timeoutMilliseconds <= 0 || timeoutMilliseconds > 180000)
        return fail(QStringLiteral("序列画面会话状态或期限无效。"));
    QElapsedTimer clock; clock.start();
    try {
        if (!session->verifySources(cancelled, error)) return false;
        SequencePictureRequest request; request.firstFrame = firstFrame; request.endFrame = endFrame; request.maximumBytes = maximumBytes;
        request.multicamGroupId = multicamGroupId;
        request.displaySize = displaySize;
        if (!makeSequenceRenderSnapshot(*session, &request.snapshot, error)) return false;
        QByteArray bytes;
        if (!encodeSequencePictureRequest(request, &bytes, error)) return false;
        auto directory = std::make_unique<platform::MediaTemporaryDirectory>("sequence-picture");
        if (!directory->isValid()) return fail(QStringLiteral("无法建立画面渲染任务目录。"));
        QFile file(directory->filePath("request.json"));
        if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly) || file.write(bytes) != bytes.size() || !file.flush())
            return fail(QStringLiteral("画面渲染请求写入失败。"));
        file.close();
        if (cancelled.load() || clock.elapsed() >= timeoutMilliseconds) return fail(QStringLiteral("画面准备已取消或超时。"));
        SequencePictureReceipt receipt;
        const auto key = cache.root.isEmpty() ? QByteArray{} : sequencePictureCacheKey(request, cache.rendererDigest);
        const bool cacheReady = !key.isEmpty() && sequenceRendererDigest(workerPath, cancelled) == cache.rendererDigest;
        auto cacheRead = SequenceCacheRead::Unavailable;
        QString cacheState = cache.root.isEmpty() || !request.snapshot.subtitles.isEmpty() || project::sequenceGraphicsUseFonts(request.snapshot.sequence.graphicTracks) ? "disabled" : "unavailable";
        if (cacheReady) cacheRead = restoreSequencePictures(cache, key, request, directory->filePath("frames.rgba64"), cancelled, &receipt);
        if (cacheRead == SequenceCacheRead::Hit) cacheState = "hit";
        else {
            if (cancelled.load() || clock.elapsed() >= timeoutMilliseconds) return fail(QStringLiteral("画面准备已取消或超时。"));
            const auto isolated = isolatedMediaWorkerEnvironment(workerPath); QJsonObject response;
            if (!runMediaWorker(workerPath, file.fileName(), {}, timeoutMilliseconds - int(clock.elapsed()), cancelled, &response, error, &isolated)) return false;
            if (!response["pictures"].isObject() || !readSequencePictureReceipt(response["pictures"].toObject(), request,
                QCryptographicHash::hash(bytes, QCryptographicHash::Sha256), &receipt, error)) return fail(QStringLiteral("画面渲染返回了不一致的回执。"));
        }
        if (!verifyOutput(directory->filePath("frames.rgba64"), receipt, cancelled, clock, timeoutMilliseconds, error)
            || !verifySequenceRenderSources(request.snapshot, cancelled, error) || !session->verifySources(cancelled, error)) return false;
        if (cancelled.load() || clock.elapsed() >= timeoutMilliseconds) return fail(QStringLiteral("画面复核已取消或超时。"));
        if (cacheReady && cacheRead != SequenceCacheRead::Hit && sequenceRendererDigest(workerPath, cancelled) == cache.rendererDigest) {
            if (storeSequencePictures(cache, key, request, directory->filePath("frames.rgba64"), receipt, cancelled))
                cacheState = cacheRead == SequenceCacheRead::Damaged ? "rebuilt" : "stored";
        }
        if (cancelled.load() || clock.elapsed() >= timeoutMilliseconds) return fail(QStringLiteral("画面缓存准备已取消或超时。"));
        if (cacheReady && (sequenceRendererDigest(workerPath, cancelled) != cache.rendererDigest
            || !session->verifySources(cancelled, error))) return fail(QStringLiteral("画面引擎或原件已变化，请重新准备预览。"));
        m_directory = std::move(directory); m_session = std::move(session); m_receipt = receipt; m_cacheState = cacheState; return true;
    } catch (const std::exception&) { return fail(QStringLiteral("画面任务异常，未发布部分结果。")); }
}
} // 命名空间 sceneforge::media
