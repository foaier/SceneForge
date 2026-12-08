#include "sequencemediasession.h"
#include "videoproxyworkflow.h"
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QFile>
#include <algorithm>

namespace sceneforge::media {
SequenceMediaSession::SequenceMediaSession() = default;
SequenceMediaSession::~SequenceMediaSession() = default;
const project::SequenceInputPlan* SequenceMediaSession::plan() const
{ return m_originals ? &m_originals->plan() : nullptr; }
QString SequenceMediaSession::originalPath(const QString& id) const
{ return m_originals ? m_originals->assetPath(id) : QString{}; }
QString SequenceMediaSession::imagePath(const QString& id) const
{ return m_originals ? m_originals->imagePath(id) : QString{}; }
const DecodedWaveSnapshot* SequenceMediaSession::audio(const QString& id, int stream) const
{
    for (const auto& source : m_audio) if (source.assetId == id && source.streamIndex == stream) return source.cache.get();
    return nullptr;
}
const StoredVideoProxySnapshot* SequenceMediaSession::videoProxy(const QString& id, int stream) const
{
    for (const auto& proxy : m_videoProxies)
        if (proxy->record().assetId == id && proxy->record().source.streamIndex == stream) return proxy.get();
    return nullptr;
}
bool SequenceMediaSession::matchesContext(const project::ProjectInfo& project, const project::ProjectDraft& draft) const
{ return m_originals && m_originals->matchesContext(project, draft); }
bool SequenceMediaSession::verifySources(const std::atomic_bool& cancelled, QString* error) const
{
    if (error) error->clear();
    if (!m_originals) { if (error) *error = QStringLiteral("实际序列尚未完成媒体准备。"); return false; }
    if (!m_originals->verifyOriginals(cancelled, error)) return false;
    for (const auto& proxy : m_videoProxies) if (!proxy->verify(cancelled, error)) return false;
    for (const auto& source : m_audio) {
        WaveAudioInfo actual;
        if (!probeWaveAudio(source.cache->path(), &actual, error, maximumWaveFileLimit)) return false;
        if (actual != source.cache->format()) {
            if (error) *error = QStringLiteral("序列声音缓存的格式已变化。");
            return false;
        }
        QFile file(source.cache->path());
        if (!file.open(QIODevice::ReadOnly) || file.size() != source.cache->format().dataBytes + 44) {
            if (error) *error = QStringLiteral("序列声音缓存缺失或长度已变化。");
            return false;
        }
        QCryptographicHash hash(QCryptographicHash::Sha256);
        qint64 total = 0;
        while (!file.atEnd()) {
            if (cancelled.load()) { if (error) *error = QStringLiteral("序列媒体复核已取消。"); return false; }
            const auto bytes = file.read(1024 * 1024);
            if (bytes.isEmpty() || bytes.size() > source.cache->format().dataBytes + 44 - total) {
                if (error) *error = QStringLiteral("序列声音缓存读取失败或长度已变化。");
                return false;
            }
            total += bytes.size();
            hash.addData(bytes);
        }
        if (total != source.cache->format().dataBytes + 44 || QString::fromLatin1(hash.result().toHex()) != source.cache->sha256()) {
            if (error) *error = QStringLiteral("序列声音缓存摘要已变化。");
            return false;
        }
    }
    if (cancelled.load()) { if (error) *error = QStringLiteral("序列媒体复核已取消。"); return false; }
    return true;
}
bool SequenceMediaSession::prepare(const project::ProjectInfo& project, const project::ProjectDraft& draft,
    const QString& versionId, const QString& workerPath, const std::atomic_bool& cancelled, QString* error,
    SequencePreparationLimits limits, const std::function<void(const QString&, int, int)>& progress)
{
    if (error) error->clear();
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    if (isPrepared()) return fail(QStringLiteral("当前序列媒体已准备，请为新版本创建独立会话。"));
    if (limits.maximumAudioBytes <= 0 || limits.maximumAudioBytes > 8LL * 1024 * 1024 * 1024
        || limits.maximumTemporaryBytes <= 0 || limits.maximumTemporaryBytes > 8LL * 1024 * 1024 * 1024
        || limits.timeoutMilliseconds <= 0 || limits.timeoutMilliseconds > 600000)
        return fail(QStringLiteral("序列媒体的时间或累计缓存限额无效。"));
    QElapsedTimer timer; timer.start();
    const auto notify = [&](const QString& phase, int done = 0, int total = 0) { if (progress) progress(phase, done, total); };
    const auto remaining = [&] { return std::min(180000, limits.timeoutMilliseconds - static_cast<int>(timer.elapsed())); };
    limits.originals.maximumTotalBytes = std::min(limits.originals.maximumTotalBytes, limits.maximumTemporaryBytes);
    auto originals = std::make_unique<SequenceAssetSnapshot>();
    notify("sources");
    if (!originals->prepare(project, draft, versionId, cancelled, error, limits.originals)) return false;
    if (remaining() <= 0) return fail(QStringLiteral("序列媒体准备超时。"));
    SequenceDecodedMedia decoded; notify("probing");
    if (!probeSequenceMedia(*originals, workerPath, cancelled, &decoded, error, remaining(),
        [&](int done, int total) { notify("probing", done, total); })) return false;
    qint64 sourceBytes = originals->imageBytes(), audioBytes = 0; int audioCount = 0;
    for (const auto& asset : originals->plan().assets) sourceBytes += asset.fileSize;
    // 在生成首份声音缓存前核对完整预算；同一资产/流只计算一次。
    for (const auto& source : decoded.sources) if (source.probe.mediaType == "audio") {
        const qint64 bytes = 44 + source.probe.sampleCount * source.probe.channels * 4;
        if (bytes > 1024LL * 1024 * 1024 || bytes > limits.maximumAudioBytes - audioBytes
            || bytes > limits.maximumTemporaryBytes - sourceBytes - audioBytes)
            return fail(QStringLiteral("序列声音缓存超过单份、累计或整体临时空间限额，请缩小本次范围。"));
        audioBytes += bytes; ++audioCount;
    }
    std::vector<AudioSource> audio; notify("audio", 0, audioCount);
    for (const auto& source : decoded.sources) if (source.probe.mediaType == "audio") {
        if (cancelled.load()) return fail(QStringLiteral("序列媒体准备已取消。"));
        if (remaining() <= 0) return fail(QStringLiteral("序列媒体准备超时。"));
        auto cache = std::make_unique<DecodedWaveSnapshot>(); const auto& facts = source.probe;
        const DecodedProbeRequest request{originals->assetPath(source.assetId), facts.sha256, facts.fileSize, facts.streamIndex, remaining()};
        if (!cache->prepare(workerPath, request, facts, cancelled, error)) return false;
        audio.push_back({source.assetId, facts.streamIndex, std::move(cache)});
        notify("audio", static_cast<int>(audio.size()), audioCount);
    }
    std::vector<std::unique_ptr<StoredVideoProxySnapshot>> videoProxies; qint64 proxyBytes = 0;
    if (limits.useVideoProxies) {
        const auto root = projectVideoProxyRoot(project.path); notify("proxies");
        for (const auto& source : decoded.sources) if (source.probe.mediaType == "video") {
            if (remaining() <= 0 || cancelled.load()) return fail(QStringLiteral("代理预览准备已取消或超时。"));
            const auto budget = std::min(2LL * 1024 * 1024 * 1024, limits.maximumTemporaryBytes - sourceBytes - audioBytes - proxyBytes);
            auto proxy = std::make_unique<StoredVideoProxySnapshot>();
            if (!proxy->prepare(root, source.assetId, source.probe, workerPath, cancelled, error, budget)) return false;
            proxyBytes += proxy->record().proxy.fileSize; videoProxies.push_back(std::move(proxy));
        }
    }
    notify("verifying");
    if (!originals->verifyOriginals(cancelled, error)) return false;
    if (cancelled.load()) return fail(QStringLiteral("序列媒体准备已取消。"));
    if (remaining() <= 0) return fail(QStringLiteral("序列媒体准备超时。"));
    m_originals = std::move(originals); m_decoded = std::move(decoded); m_audio = std::move(audio); m_audioBytes = audioBytes;
    m_videoProxies = std::move(videoProxies); m_videoProxyBytes = proxyBytes;
    return true;
}
} // 命名空间 sceneforge::media
