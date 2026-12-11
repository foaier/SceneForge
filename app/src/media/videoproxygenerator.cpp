#include "videoproxygenerator.h"
#include "avdecodedframes.h"
#include "avprobeinput.h"
#include "avproxywriter.h"
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>

namespace sceneforge::media {
bool writeVideoProxy(const DecodedProbeRequest& request, const DecodedStreamProbe& expected,
    int maximumDimension, const QString& outputPath, qint64 maximumBytes, const std::atomic_bool& cancelled,
    VideoProxyResult* output, QString* error, const std::function<void(qint64)>& progress)
{
    if (error) error->clear();
    try {
        VideoProxyPlan plan;
        requireProbe(output, QStringLiteral("缺少视频代理结果输出。"));
        if (!makeVideoProxyPlan(expected, maximumDimension, &plan, error)) return false;
        requireProbe(request.sha256 == expected.sha256 && request.fileSize == expected.fileSize
            && request.streamIndex == expected.streamIndex && request.timeoutMilliseconds > 0
            && request.timeoutMilliseconds <= maximumMediaWorkerTimeoutMilliseconds,
            QStringLiteral("代理请求与原件探测基线不一致。"));
        requireProbe(maximumBytes >= 4096 && maximumBytes <= 2LL * 1024 * 1024 * 1024, QStringLiteral("代理输出空间限额无效。"));
        const QFileInfo destination(outputPath); const auto directory = destination.dir();
        requireProbe(destination.isAbsolute() && !destination.exists() && !destination.isSymLink() && !destination.isJunction()
            && !QDir::fromNativeSeparators(outputPath).startsWith("//") && directory.exists()
            && directory.absolutePath().compare(directory.canonicalPath(), Qt::CaseInsensitive) == 0,
            QStringLiteral("代理须写入本机独占目录的新文件，不能覆盖原件或已有结果。"));
        QElapsedTimer clock; clock.start();
        const auto remaining = [&] {
            requireProbe(!cancelled.load(), QStringLiteral("视频代理生成已取消。"));
            const auto time = request.timeoutMilliseconds - clock.elapsed();
            requireProbe(time > 0, QStringLiteral("视频代理生成及核验超时，未采用部分结果。")); return int(time);
        };
        remaining(); const auto temporary = outputPath + ".part";
        AvProxyWriter writer(temporary, expected, plan, maximumBytes, cancelled);
        DecodedStreamProbe actual;
        if (!decodeMediaFrames(request, cancelled, &actual, error, progress, [&](const AVFrame* frame, const DecodedStreamProbe& facts) {
            remaining();
            requireProbe(facts.width == expected.width && facts.height == expected.height
                && facts.attributes["video"] == expected.attributes["video"], QStringLiteral("代理解码画面与已核验的来源属性不同。"));
            writer.append(frame);
        })) return false;
        requireProbe(actual.revisionId == expected.revisionId, QStringLiteral("原件探测修订发生变化，未采用代理。"));
        writer.finish();
        QFile file(temporary); requireProbe(file.open(QIODevice::ReadOnly), QStringLiteral("无法重新读取代理文件。"));
        const auto size = file.size(); QCryptographicHash hash(QCryptographicHash::Sha256); qint64 total = 0;
        requireProbe(size > 0 && size <= maximumBytes, QStringLiteral("代理文件长度超出本次限额。"));
        while (!file.atEnd()) {
            remaining(); const auto block = file.read(1024 * 1024);
            requireProbe(!block.isEmpty() && block.size() <= size - total, QStringLiteral("代理文件核验读取失败。"));
            total += block.size(); hash.addData(block);
        }
        requireProbe(total == size, QStringLiteral("代理文件长度发生变化。")); file.close();
        const DecodedProbeRequest proxyRequest{temporary, QString::fromLatin1(hash.result().toHex()), size, 0, remaining()};
        DecodedStreamProbe proxy;
        if (!probeDecodedMedia(proxyRequest, cancelled, &proxy, error)
            || !validateVideoProxyCorrespondence(expected, proxy, plan, error)) return false;
        // 代理的二次解码也可能耗时，发布前再次核对原件路径和内容。
        auto finalRequest = request; finalRequest.timeoutMilliseconds = remaining();
        AvProbeInput original(finalRequest, cancelled); original.open(); original.verifyFile(); remaining();
        writer.publish(outputPath); *output = {actual, proxy, plan}; return true;
    } catch (const std::exception& exception) {
        if (error) *error = QString::fromUtf8(exception.what());
        return false;
    }
}
} // 命名空间 sceneforge::media
