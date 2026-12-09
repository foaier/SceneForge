#include "soundmixjob.h"
#include "soundmixfile.h"
#include "../platform/pcmaudiostream.h"
#include <QFile>

namespace sceneforge::media {
QVariantMap soundMixReport(const PcmMixResult& mix, qint64 firstFrame)
{
    return {{"peak", mix.peakBeforeClamp}, {"rms", mix.rmsAfterClamp}, {"clippedSamples", mix.clippedSampleCount},
        {"overlapMilliseconds", mix.overlapFrameCount * 1000 / pcmMixSampleRate}, {"silent", mix.silentOutput},
        {"adaptiveDialoguePriority", mix.adaptiveDialoguePriority},
        {"dialoguePriorityFrames", mix.dialoguePriorityFrames},
        {"dialoguePeak", mix.dialoguePeak},
        {"durationMilliseconds", mix.format.durationMilliseconds()}, {"rangeStartMilliseconds", firstFrame * 1000.0 / pcmMixSampleRate},
        {"rangeEndMilliseconds", (firstFrame + mix.format.frameCount) * 1000.0 / pcmMixSampleRate}, {"playbackCompleted", false}};
}
SoundMixPlaybackResult playSoundMix(const QString& root, const QVariantMap& plan, qint64 firstFrame, qint64 endFrame,
    const std::atomic_bool& cancelled, const SoundMixCallbacks& callbacks)
{
    SoundMixPlaybackResult result;
    try {
        SoundMixFile prepared;
        if (!prepared.prepare(root, plan, firstFrame, endFrame, cancelled, callbacks.progress)) {
            result.cancelled = cancelled.load(); result.error = prepared.analysis().error; return result;
        }
        result.analysis = prepared.analysis();
        if (callbacks.rendered) callbacks.rendered(result.analysis);
        if (cancelled.load()) { result.cancelled = true; return result; }
        QFile output(prepared.path());
        if (!output.open(QIODevice::ReadOnly) || output.size() != result.analysis.format.dataBytes) {
            result.error = QStringLiteral("混音输出副本缺失或长度变化，未开始试听。"); return result;
        }
        const auto played = platform::streamPcmAudio(result.analysis.format, result.analysis.format.frameCount,
            [&](char* bytes, qint64 count) { return output.read(bytes, count); }, cancelled,
            [&] { if (callbacks.playbackChanged) callbacks.playbackChanged(true); });
        result.cleanupFailed = played.cleanupFailed; result.cancelled = played.cancelled; result.error = played.error;
        if (!played.success) return result;
        if (callbacks.playbackChanged) callbacks.playbackChanged(false);
        if (!prepared.verifySources(cancelled, &result.error, callbacks.progress)) { result.cancelled = cancelled.load(); return result; }
        result.cancelled = cancelled.load(); result.success = !result.cancelled;
    } catch (...) { result.error = QStringLiteral("混音预览异常中止，原件保持不变。"); }
    return result;
}
} // 命名空间 sceneforge::media
