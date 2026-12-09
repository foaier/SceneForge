#include "../media/decodedmediaprobe.h"
#include "../media/decodedframeextract.h"
#include "../media/decodedwavecache.h"
#include "../media/mediastreaminventory.h"
#include "../media/videoproxygenerator.h"
#include "mediaprobebudget.h"
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <cstdio>
#include <limits>
extern "C" {
#include <libavutil/log.h>
}

namespace {
bool integer(const QJsonValue& value, qint64 minimum, qint64 maximum)
{
    const auto number = value.toDouble(std::numeric_limits<double>::quiet_NaN());
    return value.isDouble() && number >= minimum && number <= maximum
        && number == static_cast<double>(value.toInteger(minimum - 1));
}
int respond(const QJsonObject& result, int status)
{
    QFile output; if (!output.open(stdout, QIODevice::WriteOnly)) return 2;
    const auto bytes = QJsonDocument(result).toJson(QJsonDocument::Compact) + '\n';
    return output.write(bytes) == bytes.size() && output.flush() ? status : 2;
}
}
int main(int argc, char** argv)
{
    QCoreApplication application(argc, argv);
    av_log_set_level(AV_LOG_QUIET);
    const auto arguments = application.arguments();
    const auto fail = [](const QString& message) { return respond({{"formatVersion", 1}, {"ok", false}, {"error", message}}, 1); };
    QString budgetError;
    if (!applyMediaProbeBudget(&budgetError)) return fail(budgetError);
    const bool normalize = arguments.size() == 3 && arguments[1] == "--normalize-audio";
    const bool extractAudio = arguments.size() == 3 && arguments[1] == "--extract-audio";
    const bool inventory = arguments.size() == 3 && arguments[1] == "--inspect-streams";
    const bool proxy = arguments.size() == 3 && arguments[1] == "--make-video-proxy";
    const bool extractFrame = arguments.size() == 3 && arguments[1] == "--extract-frame";
    if (arguments.size() != 2 && !normalize && !extractAudio && !inventory && !proxy && !extractFrame) return fail(QStringLiteral("需要一份本机媒体任务请求。"));
    QFile file(arguments.last()); const QFileInfo info(file);
    if (!info.isAbsolute() || !info.isFile() || info.isSymLink() || !file.open(QIODevice::ReadOnly)
        || file.size() <= 0 || file.size() > 16384) return fail(QStringLiteral("媒体探测请求文件无效。"));
    QJsonParseError parse; const auto document = QJsonDocument::fromJson(file.read(16385), &parse);
    if (parse.error != QJsonParseError::NoError || !document.isObject()) return fail(QStringLiteral("媒体探测请求不是有效对象。"));
    const auto object = document.object(); const auto keys = object.keys();
    QSet<QString> expectedKeys{"formatVersion", "path", "sha256", "fileSize", "streamIndex", "timeoutMilliseconds", "trimAudioPadding"};
    if (normalize || extractAudio) { expectedKeys.insert("expectedProbe"); expectedKeys.insert("maximumBytes"); }
    if (proxy) { expectedKeys.insert("expectedProbe"); expectedKeys.insert("maximumBytes"); expectedKeys.insert("maximumDimension"); }
    if (extractFrame) { expectedKeys.insert("expectedProbe"); expectedKeys.insert("maximumBytes"); expectedKeys.insert("frameIndex"); }
    if (QSet<QString>(keys.begin(), keys.end()) != expectedKeys
        || object["formatVersion"] != QJsonValue(1) || !object["path"].isString() || !object["sha256"].isString()
        || !integer(object["fileSize"], 1, 8LL * 1024 * 1024 * 1024) || !integer(object["streamIndex"], 0, 255)
        || !integer(object["timeoutMilliseconds"], 1, sceneforge::media::maximumMediaWorkerTimeoutMilliseconds)
        || !object["trimAudioPadding"].isBool()) return fail(QStringLiteral("媒体探测请求字段无效。"));
    sceneforge::media::DecodedProbeRequest request{object["path"].toString(), object["sha256"].toString(),
        object["fileSize"].toInteger(), object["streamIndex"].toInt(), object["timeoutMilliseconds"].toInt(),
        object["trimAudioPadding"].toBool()};
    sceneforge::media::DecodedStreamProbe probe; QString error; const std::atomic_bool cancelled{false};
    if (extractFrame) {
        qint64 frameIndex = -1;
        if (!integer(object["maximumBytes"], 4096, 512LL * 1024 * 1024)
            || !integer(object["frameIndex"], 0, 86400LL * 240)
            || !sceneforge::media::readDecodedProbe(object["expectedProbe"].toObject(), &probe, &error))
            return fail(QStringLiteral("抽帧请求缺少有效的视频基线、帧号或空间限额。"));
        frameIndex = object["frameIndex"].toInteger();
        sceneforge::media::DecodedFrameResult frame;
        if (!sceneforge::media::writeDecodedFramePng(request, probe, frameIndex, info.dir().filePath("frame.png"),
            object["maximumBytes"].toInteger(), cancelled, &frame, &error)) return fail(error);
        return respond({{"formatVersion", 1}, {"ok", true}, {"frame", QJsonObject{
            {"source", sceneforge::media::decodedProbeJson(frame.source)}, {"frameIndex", frame.frameIndex},
            {"width", frame.width}, {"height", frame.height}, {"sha256", frame.sha256}, {"fileSize", frame.fileSize},
            {"format", "png-rgba"}}}}, 0);
    }
    if (proxy) {
        if (!integer(object["maximumBytes"], 4096, 2LL * 1024 * 1024 * 1024)
            || !integer(object["maximumDimension"], 320, 1920)
            || !sceneforge::media::readDecodedProbe(object["expectedProbe"].toObject(), &probe, &error))
            return fail(QStringLiteral("视频代理请求缺少有效的来源基线、尺寸或空间限额。"));
        sceneforge::media::VideoProxyResult result;
        if (!sceneforge::media::writeVideoProxy(request, probe, object["maximumDimension"].toInt(), info.dir().filePath("proxy.mkv"),
            object["maximumBytes"].toInteger(), cancelled, &result, &error)) return fail(error);
        return respond({{"formatVersion", 1}, {"ok", true}, {"proxy", QJsonObject{
            {"source", sceneforge::media::decodedProbeJson(result.source)}, {"decoded", sceneforge::media::decodedProbeJson(result.proxy)},
            {"maximumDimension", result.plan.maximumDimension}}}}, 0);
    }
    if (inventory) {
        sceneforge::media::MediaStreamInventory streams;
        if (!sceneforge::media::inspectMediaStreams(request, cancelled, &streams, &error)) return fail(error);
        return respond({{"formatVersion", 1}, {"ok", true}, {"inventory", sceneforge::media::mediaStreamInventoryJson(streams)}}, 0);
    }
    if (normalize || extractAudio) {
        if (!integer(object["maximumBytes"], 45, 1024LL * 1024 * 1024)
            || !sceneforge::media::readDecodedProbe(object["expectedProbe"].toObject(), &probe, &error))
            return fail(QStringLiteral("声音缓存请求的探测基线或空间限额无效。"));
        sceneforge::media::DecodedWaveResult cache;
        const auto outputName = extractAudio ? QStringLiteral("audio.wav") : QStringLiteral("decoded.wav");
        if (!sceneforge::media::writeDecodedWaveCache(request, probe, info.dir().filePath(outputName),
            object["maximumBytes"].toInteger(), cancelled, &cache, &error)) return fail(error);
        return respond({{"formatVersion", 1}, {"ok", true}, {extractAudio ? "audio" : "cache", QJsonObject{
            {"source", sceneforge::media::decodedProbeJson(cache.source)}, {"sha256", cache.sha256}, {"fileSize", cache.fileSize}}}}, 0);
    }
    if (!sceneforge::media::probeDecodedMedia(request, cancelled, &probe, &error)) return fail(error);
    return respond({{"formatVersion", 1}, {"ok", true}, {"probe", sceneforge::media::decodedProbeJson(probe)}}, 0);
}
