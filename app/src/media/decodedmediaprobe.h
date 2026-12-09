#pragma once
#include "frametime.h"
#include <QJsonObject>
#include <QString>
#include <atomic>
#include <functional>

namespace sceneforge::media {
constexpr int maximumMediaWorkerTimeoutMilliseconds = 12 * 60 * 60 * 1000;
struct DecodedProbeRequest {
    QString path, sha256;
    qint64 fileSize = 0;
    int streamIndex = -1;
    int timeoutMilliseconds = 120000;
    bool trimAudioPadding = false;
};
struct DecodedStreamProbe {
    QString sha256, revisionId, decoderId, mediaType;
    qint64 fileSize = 0;
    int streamIndex = -1;
    int timeBaseNumerator = 0, timeBaseDenominator = 1;
    qint64 firstTimestamp = 0, endTimestamp = 0, frameCount = 0, sampleCount = 0;
    int width = 0, height = 0, sampleRate = 0, channels = 0;
    FrameRate frameRate{0, 1};
    bool timestampsKnown = false, endKnown = false, continuous = false;
    bool constantFrameRate = false, progressive = false;
    QJsonObject attributes;
};
// 完整解码选定流并复核原件；结果只证明所记录的解码事实，不证明实时播放/色彩输出能力。
// 失败、超时或取消不覆盖 output；progress 在调用线程内执行，用于后台任务进度与取消。
bool probeDecodedMedia(const DecodedProbeRequest& request, const std::atomic_bool& cancelled,
    DecodedStreamProbe* output, QString* error, const std::function<void(qint64)>& progress = {});
QJsonObject decodedProbeJson(const DecodedStreamProbe& probe);
QString decodedProbeRevision(const DecodedStreamProbe& probe);
// 校验进程回执的完整字段、范围与修订一致性；不接受外部回执替代实际探测。
bool readDecodedProbe(const QJsonObject& json, DecodedStreamProbe* output, QString* error);
} // 命名空间 sceneforge::media
