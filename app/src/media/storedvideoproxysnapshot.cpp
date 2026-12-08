#include "storedvideoproxysnapshot.h"
#include "videoproxystore.h"
#include "videoproxyworker.h"
#include "decodedmediaprobeclient.h"
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>

namespace sceneforge::media {
namespace {
bool fail(QString* error, const QString& message) { if (error) *error = message; return false; }
bool transfer(const QString& path, const DecodedStreamProbe& expected, QIODevice* destination,
    const std::atomic_bool& cancelled, QString* error)
{
    const QFileInfo info(path); QFile file(path);
    if (!info.isFile() || info.isSymLink() || info.isJunction() || !file.open(QIODevice::ReadOnly) || file.size() != expected.fileSize)
        return fail(error, QStringLiteral("代理读取副本缺失、被重定向或长度已变化。"));
    QCryptographicHash hash(QCryptographicHash::Sha256); QElapsedTimer clock; clock.start(); qint64 total = 0;
    while (!file.atEnd()) {
        if (cancelled.load() || clock.elapsed() >= 120000) return fail(error, QStringLiteral("代理读取副本准备已取消或超时。"));
        const auto bytes = file.read(1024 * 1024);
        if (bytes.isEmpty() || bytes.size() > expected.fileSize - total || (destination && destination->write(bytes) != bytes.size()))
            return fail(error, QStringLiteral("代理读取副本未完整复制或核验。"));
        total += bytes.size(); hash.addData(bytes);
    }
    return (!cancelled.load() && total == expected.fileSize && QString::fromLatin1(hash.result().toHex()) == expected.sha256)
        || fail(error, QStringLiteral("代理读取副本已变化或任务已取消。"));
}
}
bool StoredVideoProxySnapshot::prepare(const QString& root, const QString& assetId, const DecodedStreamProbe& source,
    const QString& worker, const std::atomic_bool& cancelled, QString* error, qint64 maximumBytes)
{
    if (error) error->clear();
    if (m_directory) return fail(error, QStringLiteral("代理读取会话已封存，请创建新会话。"));
    VideoProxyRecord record;
    const auto state = loadVideoProxyRecord(root, assetId, source.streamIndex, &record, error);
    if (state == VideoProxyStoreState::Missing) return fail(error, QStringLiteral("选定视频流尚无代理，请生成代理或选择原件预览。"));
    if (state == VideoProxyStoreState::Invalid) return false;
    if (maximumBytes <= 0 || maximumBytes > 2LL * 1024 * 1024 * 1024 || record.proxy.fileSize > maximumBytes)
        return fail(error, QStringLiteral("代理读取副本超过本次剩余临时空间限额。"));
    if (decodedProbeJson(record.source) != decodedProbeJson(source)
        || videoProxyGeneratorDigest(worker, cancelled, error) != record.generatorDigest)
        return fail(error, QStringLiteral("代理与当前原件或生成组件不对应，请重新生成或选择原件预览。"));
    if (!verifyStoredVideoProxy(root, record, cancelled, error)) return false;
    auto directory = std::make_unique<platform::MediaTemporaryDirectory>("video-proxy");
    if (!directory->isValid()) return fail(error, QStringLiteral("无法建立代理读取副本目录。"));
    QFile copy(directory->filePath("proxy.mkv"));
    if (!copy.open(QIODevice::WriteOnly | QIODevice::NewOnly)
        || !transfer(storedVideoProxyPath(root, record), record.proxy, &copy, cancelled, error) || !copy.flush())
        return fail(error, QStringLiteral("无法完整封存代理读取副本，未开始代理预览。"));
    copy.close();
    DecodedStreamProbe actual;
    const DecodedProbeRequest request{directory->filePath("proxy.mkv"), record.proxy.sha256, record.proxy.fileSize, 0};
    if (!probeMediaInWorker(worker, request, cancelled, &actual, error)) return false;
    if (decodedProbeJson(actual) != decodedProbeJson(record.proxy))
        return fail(error, QStringLiteral("代理读取副本的实际解码与登记不一致。"));
    if (!verifyStoredVideoProxy(root, record, cancelled, error)
        || videoProxyGeneratorDigest(worker, cancelled, error) != record.generatorDigest)
        return fail(error, QStringLiteral("准备期间代理登记、文件或生成组件发生变化，请重试。"));
    m_root = root; m_worker = worker; m_record = record; m_directory = std::move(directory); return true;
}
bool StoredVideoProxySnapshot::verify(const std::atomic_bool& cancelled, QString* error) const
{
    if (error) error->clear();
    if (!m_directory || !platform::isMediaTemporaryFile(path(), "video-proxy"))
        return fail(error, QStringLiteral("代理读取副本尚未准备或归属已变化。"));
    return verifyStoredVideoProxy(m_root, m_record, cancelled, error)
        && transfer(path(), m_record.proxy, nullptr, cancelled, error)
        && (videoProxyGeneratorDigest(m_worker, cancelled, error) == m_record.generatorDigest
            || fail(error, QStringLiteral("代理生成组件已变化，请重新准备。")));
}
} // 命名空间 sceneforge::media
