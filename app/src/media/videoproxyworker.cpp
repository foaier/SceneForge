#include "videoproxyworker.h"
#include "decodedmediaprobeclient.h"
#include "mediaworkerclient.h"
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>

namespace sceneforge::media {
QString videoProxyGeneratorDigest(const QString& worker, const std::atomic_bool& cancelled, QString* error)
{
    if (error) error->clear();
    const auto fail = [&] { if (error) *error = QStringLiteral("代理生成组件无法完整核验，或核验已取消／超时。"); return QString{}; };
    const QFileInfo executable(worker);
    if (!executable.isAbsolute()) return fail();
    const QDir root(executable.absolutePath());
    const QStringList names{executable.fileName(), "avcodec-62.dll", "avformat-62.dll", "avutil-60.dll", "swresample-6.dll", "swscale-9.dll"};
    QCryptographicHash hash(QCryptographicHash::Sha256); QElapsedTimer clock; clock.start(); qint64 total = 0;
    for (const auto& name : names) {
        const QFileInfo info(root.filePath(name)); QFile file(info.absoluteFilePath());
        if (!info.isFile() || info.isSymLink() || info.isJunction()
            || info.absoluteFilePath().compare(info.canonicalFilePath(), Qt::CaseInsensitive) != 0
            || !file.open(QIODevice::ReadOnly) || file.size() <= 0 || file.size() > 1024LL * 1024 * 1024 - total) return fail();
        const auto size = file.size(); total += size;
        hash.addData(name.toUtf8()); hash.addData(QByteArray(1, '\0')); hash.addData(QByteArray::number(size));
        QCryptographicHash component(QCryptographicHash::Sha256); qint64 read = 0;
        while (!file.atEnd()) {
            if (cancelled.load() || clock.elapsed() >= 30000) return fail();
            const auto bytes = file.read(1024 * 1024);
            if (bytes.isEmpty() || bytes.size() > size - read) return fail();
            component.addData(bytes); read += bytes.size();
        }
        if (read != size || file.size() != size) return fail();
        hash.addData(component.result());
    }
    if (cancelled.load() || clock.elapsed() >= 30000) return fail();
    return QString::fromLatin1(hash.result().toHex());
}
bool GeneratedVideoProxy::prepare(const QString& worker, const DecodedProbeRequest& request, const DecodedStreamProbe& source,
    int maximumDimension, const QString& generatorDigest, const std::atomic_bool& cancelled, QString* error)
{
    if (error) error->clear();
    const auto fail = [&](const QString& text) { if (error) *error = text; return false; };
    if (m_directory) return fail(QStringLiteral("请为新的代理生成任务建立独立副本。"));
    VideoProxyPlan plan;
    if (!makeVideoProxyPlan(source, maximumDimension, &plan, error)) return false;
    if (source.sha256 != request.sha256 || source.fileSize != request.fileSize || source.streamIndex != request.streamIndex
        || generatorDigest.size() != 64 || videoProxyGeneratorDigest(worker, cancelled, error) != generatorDigest)
        return fail(QStringLiteral("代理生成的原件或组件已变化，请重新检查方案。"));
    auto directory = std::make_unique<platform::MediaTemporaryDirectory>("video-proxy");
    if (!directory->isValid()) return fail(QStringLiteral("无法建立代理生成任务目录。"));
    auto json = mediaWorkerRequest(request); json["expectedProbe"] = decodedProbeJson(source);
    json["maximumDimension"] = maximumDimension; json["maximumBytes"] = 2LL * 1024 * 1024 * 1024;
    const auto requestPath = directory->filePath("request.json");
    if (!writeMediaWorkerRequest(requestPath, json, error)) return false;
    QJsonObject response;
    if (!runMediaWorker(worker, requestPath, {"--make-video-proxy"}, request.timeoutMilliseconds, cancelled, &response, error)) return false;
    const auto receipt = response["proxy"].toObject(); DecodedStreamProbe original, proxy;
    if (receipt.size() != 3 || receipt["maximumDimension"] != QJsonValue(maximumDimension)
        || !readDecodedProbe(receipt["source"].toObject(), &original, error)
        || !readDecodedProbe(receipt["decoded"].toObject(), &proxy, error)
        || decodedProbeJson(original) != decodedProbeJson(source) || !validateVideoProxyCorrespondence(source, proxy, plan, error))
        return fail(QStringLiteral("代理生成回执与确认的原件或方案不符，未采用结果。"));
    DecodedStreamProbe verified;
    const DecodedProbeRequest verify{directory->filePath("proxy.mkv"), proxy.sha256, proxy.fileSize, 0};
    if (!probeMediaInWorker(worker, verify, cancelled, &verified, error)) return false;
    if (decodedProbeJson(verified) != decodedProbeJson(proxy)
        || videoProxyGeneratorDigest(worker, cancelled, error) != generatorDigest)
        return fail(QStringLiteral("代理实际文件或生成组件已变化，未采用结果。"));
    m_proxy = std::move(proxy); m_directory = std::move(directory); return true;
}
} // 命名空间 sceneforge::media
