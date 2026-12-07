#include "wavestreamjob.h"
#include "../platform/pcmaudiostream.h"
#include "audiodecodesnapshot.h"
#include <QFile>

namespace sceneforge::media {
WaveStreamResult playWaveStream(const QString& root, const QVariantMap& asset, const WaveAudioInfo& expected,
    qint64 firstFrame, qint64 endFrame, const std::atomic_bool& cancelled, const std::function<void(bool)>& phaseChanged)
{
    WaveStreamResult result;
    AudioDecodeSnapshot prepared;
    if (!prepared.prepare(root, asset, cancelled, &result.error)) { result.cancelled = cancelled.load(); return result; }
    const auto actual = prepared.format(); QFile snapshot(prepared.pcmPath());
    if (actual != expected || !snapshot.open(QIODevice::ReadOnly)) {
        result.error = QStringLiteral("声音解码结构与登记信息不一致或无法读取，未开始试听。"); return result;
    }
    if (firstFrame < 0 || endFrame <= firstFrame || endFrame > actual.frameCount
        || !snapshot.seek(actual.dataOffset + firstFrame * actual.frameBytes)) {
        result.error = QStringLiteral("试听范围无效或无法定位。"); return result;
    }
    const auto played = platform::streamPcmAudio(actual, endFrame - firstFrame,
        [&](char* bytes, qint64 count) { return snapshot.read(bytes, count); }, cancelled,
        [&] { if (phaseChanged) phaseChanged(true); });
    result.cancelled = played.cancelled; result.error = played.error; result.cleanupFailed = played.cleanupFailed;
    result.warning = played.warning;
    result.submittedBytes = played.submittedBytes; result.maximumBufferedBytes = played.maximumBufferedBytes;
    if (!played.success) return result;
    if (phaseChanged) phaseChanged(false);
    // 试听使用已验证的独立副本；播放期间原件若被修改，结束时明确报错。
    if (!prepared.verifySource(cancelled, &result.error)) {
        result.cancelled = cancelled.load();
        if (result.error.isEmpty() && !result.cancelled) result.error = QStringLiteral("试听期间声音路径变化，请重新导入。");
        return result;
    }
    result.cancelled = cancelled.load(); result.success = !result.cancelled;
    return result;
}
}
