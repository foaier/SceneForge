#include "pcmmixer.h"
#include "pcmmixrenderer.h"

namespace sceneforge::media {
PcmMixResult mixPcmPreview(const QList<PcmMixInput>& inputs, const std::atomic_bool& cancelled,
                          double duckGain, int duckRampMilliseconds, bool adaptiveDialoguePriority)
{
    PcmMixResult result;
    if (cancelled.load()) { result.cancelled = true; return result; }
    QList<PcmMixSource> sources; qint64 totalBytes = 0;
    for (const auto& input : inputs) {
        totalBytes += input.pcm.size();
        if (input.format.frameBytes <= 0 || input.pcm.isEmpty() || input.pcm.size() > 32LL * 1024 * 1024
            || input.pcm.size() % input.format.frameBytes || totalBytes > 64LL * 1024 * 1024) {
            result.error = QStringLiteral("内存混音的输入 PCM 无效或超出上限。"); return result;
        }
        sources.append({input.format, input.pcm.size() / input.format.frameBytes, input.startMilliseconds, input.gain,
            input.muted, input.dialogue, input.duckForDialogue,
            [bytes = input.pcm, frameBytes = input.format.frameBytes](qint64 begin, qint64 end, QString*) {
                return bytes.mid(begin * frameBytes, (end - begin) * frameBytes);
            }});
    }
    const auto frames = pcmMixDurationFrames(sources, &result.error);
    if (frames <= 0) return result;
    if (frames > 32LL * 1024 * 1024 / 4) { result.error = QStringLiteral("内存混音输出超过 32 MiB，请使用分块文件试听。"); return result; }
    QByteArray bytes; bytes.reserve(frames * 4);
    result = renderPcmMixBlocks(sources, 0, frames, [&](const QByteArray& block, QString*) { bytes.append(block); return true; },
        cancelled, duckGain, duckRampMilliseconds, 4800, adaptiveDialoguePriority);
    if (result.success) result.pcm = std::move(bytes);
    return result;
}
} // 命名空间 sceneforge::media
