#include "audiosignalcheckjob.h"
#include "audiodecodesnapshot.h"
#include <QDateTime>

namespace sceneforge::media {
SignalAnalysisResult checkAudioSignal(const QString& root, const QVariantMap& asset,
    const project::AudioClipDraft& clip, const std::atomic_bool& cancelled, const std::function<void(int)>& progress)
{
    SignalAnalysisResult result;
    AudioDecodeSnapshot source;
    if (!source.prepare(root, asset, cancelled, &result.error)) return result;
    if (source.format() != clip.format || clip.assetId != asset.value("id").toString()) {
        result.error = QStringLiteral("实际声音格式或身份与候选记录不一致，请重新核对原件。"); return result;
    }
    result = analyzePcmSignal(source.pcmPath(), source.format(), clip.firstFrame, clip.endFrame, cancelled, progress);
    if (!result.success) return result;
    if (!source.verifySource(cancelled, &result.error) || cancelled.load()) {
        result.success = false; result.report.clear(); return result;
    }
    result.report.insert("candidateId", clip.id);
    result.report.insert("assetId", clip.assetId);
    result.report.insert("sha256", asset.value("sha256"));
    result.report.insert("checkedAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
    return result;
}
}
