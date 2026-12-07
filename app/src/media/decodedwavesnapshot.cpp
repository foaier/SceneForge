#include "decodedwavesnapshot.h"
#include "mediaworkerclient.h"
#include "../platform/mediatemporarydirectory.h"
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>

namespace sceneforge::media {
DecodedWaveSnapshot::DecodedWaveSnapshot() = default;
DecodedWaveSnapshot::~DecodedWaveSnapshot() = default;
QString DecodedWaveSnapshot::path() const
{ return m_directory ? m_directory->filePath("decoded.wav") : QString{}; }
bool DecodedWaveSnapshot::prepare(const QString& workerPath, const DecodedProbeRequest& request,
    const DecodedStreamProbe& expected, const std::atomic_bool& cancelled, QString* error, qint64 maximumBytes)
{
    if (error) error->clear();
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    if (m_directory) return fail(QStringLiteral("当前声音缓存已完成，请为新任务创建独立副本。"));
    if (cancelled.load()) return fail(QStringLiteral("声音缓存生成已取消。"));
    DecodedStreamProbe checked;
    if (!readDecodedProbe(decodedProbeJson(expected), &checked, error)) return false;
    if (maximumBytes <= 44 || maximumBytes > 1024LL * 1024 * 1024 || expected.mediaType != "audio"
        || expected.sha256 != request.sha256 || expected.fileSize != request.fileSize || expected.streamIndex != request.streamIndex
        || request.timeoutMilliseconds <= 0 || request.timeoutMilliseconds > 180000)
        return fail(QStringLiteral("声音缓存请求与实际探测不一致或超出限额。"));
    QElapsedTimer clock; clock.start();
    auto directory = std::make_unique<platform::MediaTemporaryDirectory>("sequence-audio");
    if (!directory->isValid()) return fail(QStringLiteral("无法建立声音缓存目录。"));
    auto json = mediaWorkerRequest(request); json.insert("expectedProbe", decodedProbeJson(expected)); json.insert("maximumBytes", maximumBytes);
    const auto requestPath = directory->filePath("request.json");
    if (!writeMediaWorkerRequest(requestPath, json, error)) return false;
    QJsonObject response;
    if (!runMediaWorker(workerPath, requestPath, {"--normalize-audio"}, request.timeoutMilliseconds, cancelled, &response, error)) return false;
    const auto cache = response["cache"].toObject();
    DecodedStreamProbe actual;
    if (cache.size() != 3 || !readDecodedProbe(cache["source"].toObject(), &actual, error))
        return fail(QStringLiteral("声音缓存返回了不完整的来源回执。"));
    if (decodedProbeJson(actual) != decodedProbeJson(expected)) return fail(QStringLiteral("声音缓存的实际来源与本次探测不一致。"));
    const auto filePath = directory->filePath("decoded.wav"); const QFileInfo info(filePath);
    const qint64 byteCount = 44 + expected.sampleCount * expected.channels * 4;
    if (!info.isFile() || info.isSymLink() || info.isJunction() || info.size() != byteCount || byteCount > maximumBytes
        || cache["fileSize"] != QJsonValue(byteCount) || !cache["sha256"].isString())
        return fail(QStringLiteral("声音缓存的实际文件与回执大小不符。"));
    WaveAudioInfo format;
    if (!probeWaveAudio(filePath, &format, error, maximumBytes)) return false;
    if (!format.floatingPoint || format.bitsPerSample != 32 || format.frameCount != expected.sampleCount
        || format.sampleRate != expected.sampleRate || format.channels != expected.channels || format.dataOffset != 44)
        return fail(QStringLiteral("声音缓存的实际采样格式或范围不符。"));
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) return fail(QStringLiteral("无法读取声音缓存。"));
    QCryptographicHash hash(QCryptographicHash::Sha256); qint64 total = 0;
    while (!file.atEnd()) {
        if (cancelled.load()) return fail(QStringLiteral("声音缓存校验已取消。"));
        if (clock.elapsed() >= request.timeoutMilliseconds) return fail(QStringLiteral("声音缓存校验超时。"));
        const auto bytes = file.read(1024 * 1024);
        if (bytes.isEmpty() || total + bytes.size() > byteCount) return fail(QStringLiteral("声音缓存读取失败或长度已变化。"));
        total += bytes.size(); hash.addData(bytes);
    }
    const auto digest = QString::fromLatin1(hash.result().toHex());
    if (total != byteCount || digest != cache["sha256"].toString()) return fail(QStringLiteral("声音缓存摘要不一致。"));
    if (cancelled.load() || clock.elapsed() >= request.timeoutMilliseconds) return fail(QStringLiteral("声音缓存校验已取消或超时。"));
    m_directory = std::move(directory); m_format = format; m_source = actual; m_sha256 = digest; return true;
}
} // 命名空间 sceneforge::media
