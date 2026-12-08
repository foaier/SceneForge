#include "sequencemotionjob.h"
#include "mediaworkerclient.h"
#include "sequencecompatibility.h"
#include "sequencepicture.h"
#include "../platform/mediatemporarydirectory.h"
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <algorithm>
#include <exception>

namespace sceneforge::media {
SequenceMotionOutcome analyzeSequenceMotionInput(const project::ProjectInfo& project, const project::ProjectDraft& draft,
    const QString& version, const FrameMotionSettings& settings, int maximumDimension, const SequenceMotionWorkers& workers,
    const std::atomic_bool& cancelled, const QString& consent)
{
    SequenceMotionOutcome result; QElapsedTimer clock; clock.start();
    const auto remaining = [&] { return workers.timeoutMilliseconds - int(clock.elapsed()); };
    const auto fail = [&](const QString& text) { result.error = text; return result; };
    if (workers.timeoutMilliseconds <= 0 || workers.timeoutMilliseconds > 180000 || (maximumDimension != 320 && maximumDimension != 640 && maximumDimension != 1280))
        return fail(QStringLiteral("运动分析的处理期限或分析尺寸无效。"));
    try {
        SequenceMediaSession session; SequencePreparationLimits limits; limits.timeoutMilliseconds = workers.timeoutMilliseconds;
        if (!session.prepare(project,draft,version,workers.probe,cancelled,&result.error,limits)) return result;
        SequenceMotionRequest request; request.settings = settings;
        if (!makeSequenceRenderSnapshot(session,&request.snapshot,&result.error)) return result;
        const auto& sequence = request.snapshot.sequence;
        request.displaySize = scaledSequenceDisplaySize({sequence.width,sequence.height},maximumDimension);
        QByteArray bytes;
        if (!encodeSequenceMotionRequest(request,&bytes,&result.error)) return result;
        const auto& clip = sequence.videoTracks[0].clips[0];
        // 复用实际来源属性和显示转换判定，不创建整段预览缓存；确认身份不含每次变化的临时路径。
        SequencePreviewPlan inspection; inspection.firstFrame = 0; inspection.endFrame = clip.sourceOut - clip.sourceIn;
        inspection.displaySize = request.displaySize; inspection.maximumDimension = maximumDimension;
        auto compatibility = sequenceCompatibilityReview(session,inspection);
        compatibility.remove("digest");
        compatibility["motionKind"] = settings.kind == FrameMotionKind::region ? "region" : "camera";
        compatibility["algorithm"] = sequenceMotionAlgorithm(settings.kind);
        compatibility["region"] = QVariantList{settings.region.x(),settings.region.y(),settings.region.width(),settings.region.height()};
        compatibility["firstSourceFrame"] = clip.sourceIn; compatibility["endSourceFrame"] = clip.sourceOut;
        const auto digest = QString::fromLatin1(QCryptographicHash::hash(QJsonDocument::fromVariant(compatibility).toJson(QJsonDocument::Compact),QCryptographicHash::Sha256).toHex());
        compatibility["digest"] = digest; result.compatibility = compatibility;
        if (cancelled.load() || remaining() <= 0) return fail(QStringLiteral("运动分析已取消或准备超时。"));
        if (!compatibility["allowed"].toBool()) return fail(QStringLiteral("原件属性未知或不支持，请检查来源限制并准备兼容副本。"));
        if (compatibility["requiresConfirmation"].toBool() && consent != digest) {
            result.confirmationNeeded = true;
            return fail(QStringLiteral("请查看并确认本次运动分析的显示转换与素材限制；尚未分析画面。"));
        }
        platform::MediaTemporaryDirectory directory("sequence-motion");
        if (!directory.isValid()) return fail(QStringLiteral("无法建立运动分析任务目录。"));
        const auto path = directory.filePath("request.json"); QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly) || file.write(bytes) != bytes.size() || !file.flush())
            return fail(QStringLiteral("无法保存运动分析请求。"));
        file.close(); QJsonObject response;
        const auto environment = isolatedMediaWorkerEnvironment(workers.motion);
        if (!runMediaWorker(workers.motion,path,{},remaining(),cancelled,&response,&result.error,&environment)) return result;
        const auto requestHash = QCryptographicHash::hash(bytes,QCryptographicHash::Sha256);
        if (!response["motion"].isObject()) return fail(QStringLiteral("运动分析回执缺少结果身份。"));
        const auto receipt = response["motion"].toObject();
        if (receipt.keys() != QStringList{"bytes","complete","frames","requestSha256","sha256"}
            || receipt["requestSha256"] != QString::fromLatin1(requestHash.toHex()) || !receipt["complete"].isBool()
            || !receipt["bytes"].isDouble() || !receipt["frames"].isDouble() || !receipt["sha256"].isString())
            return fail(QStringLiteral("运动分析回执的请求身份或字段不一致。"));
        const auto dataPath = directory.filePath("analysis.json");
        if (!platform::isMediaTemporaryFile(dataPath,"sequence-motion")) return fail(QStringLiteral("运动分析结果文件缺失或位置已变化。"));
        QFile data(dataPath);
        if (!data.open(QIODevice::ReadOnly) || data.size() <= 0 || data.size() > maximumMotionResultBytes || receipt["bytes"] != QJsonValue(data.size()))
            return fail(QStringLiteral("运动分析结果的大小与回执不符。"));
        const auto encoded = data.read(maximumMotionResultBytes + 1);
        if (encoded.size() != data.size() || receipt["sha256"] != QString::fromLatin1(QCryptographicHash::hash(encoded,QCryptographicHash::Sha256).toHex()))
            return fail(QStringLiteral("运动分析结果已变化，未采用旧数据。"));
        data.close(); SequenceMotionResult analysis;
        if (!decodeSequenceMotionResult(encoded,request,requestHash,&analysis,&result.error)) return result;
        if (receipt["frames"] != QJsonValue(analysis.observations.size()) || receipt["complete"] != QJsonValue(analysis.complete))
            return fail(QStringLiteral("运动分析的帧数或完成状态与回执不符。"));
        if (!verifySequenceRenderSources(request.snapshot,cancelled,&result.error) || !session.verifySources(cancelled,&result.error)) return result;
        if (cancelled.load() || remaining() <= 0) return fail(QStringLiteral("运动分析已取消或超时，未采用返回结果。"));
        result.analysis = std::move(analysis); result.requestSha256 = requestHash; result.success = true; return result;
    } catch (const std::exception&) { return fail(QStringLiteral("运动分析任务异常，未采用部分结果。")); }
}
}
