#include "sequenceeffectreferencejob.h"
#include "sequencecompatibility.h"
#include "sequencepicturesnapshot.h"
#include <QBuffer>
#include <QColorSpace>
#include <QElapsedTimer>
#include <QImage>
#include <algorithm>

namespace sceneforge::media {
SequenceEffectReferenceResult renderSequenceEffectReference(const project::ProjectInfo& project,
    const project::ProjectDraft& draft, const QString& version, const SequenceEffectReferenceWorkers& workers,
    const std::atomic_bool& cancelled, const QString& consent)
{
    SequenceEffectReferenceResult result;
    QElapsedTimer clock; clock.start();
    const auto remaining = [&] { return workers.timeoutMilliseconds - int(clock.elapsed()); };
    const auto fail = [&](const QString& message) { result.error = message; return result; };
    if (workers.timeoutMilliseconds <= 0 || workers.timeoutMilliseconds > 180000)
        return fail(QStringLiteral("素材参照的准备期限无效。"));
    const auto sequence = std::find_if(draft.editSequences.cbegin(), draft.editSequences.cend(),
        [&](const auto& value) { return value.versionId == version; });
    SequencePreviewPlan plan;
    if (sequence == draft.editSequences.cend() || sequence->videoTracks.size() != 1
        || sequence->videoTracks.first().clips.size() != 1 || !sequence->audioTracks.isEmpty()
        || !makeSequencePreviewPlan(*sequence, 0, 1, 640, &plan, &result.error)) return result;
    auto session = std::make_shared<SequenceMediaSession>();
    SequencePreparationLimits limits; limits.timeoutMilliseconds = workers.timeoutMilliseconds;
    if (!session->prepare(project, draft, version, workers.probe, cancelled, &result.error, limits)) return result;
    if (cancelled.load() || remaining() <= 0) return fail(QStringLiteral("素材参照已取消或准备超时。"));
    auto compatibility = sequenceCompatibilityReview(*session, plan);
    if (!compatibility.value("allowed").toBool()) {
        result.compatibility = compatibility;
        return fail(QStringLiteral("当前素材存在未知或不支持的属性，请查看来源限制并准备兼容副本。"));
    }
    if (compatibility.value("requiresConfirmation").toBool() && consent != compatibility.value("digest").toString()) {
        result.compatibility = compatibility; result.confirmationNeeded = true;
        return fail(QStringLiteral("请查看并确认本次素材参照的处理限制；尚未转换画面。"));
    }
    SequencePictureSnapshot picture; SequenceVideoFrame frame;
    if (!picture.prepare(workers.picture, session, 0, 1, cancelled, &result.error, remaining(),
        maximumSequencePictureBytes, plan.displaySize)
        || !picture.readFrame(0, cancelled, &frame, &result.error)
        || !picture.verifySources(cancelled, &result.error)) return result;
    static_assert(Q_BYTE_ORDER == Q_LITTLE_ENDIAN);
    QImage image(reinterpret_cast<const uchar*>(frame.rgba64.constData()), frame.width, frame.height,
        frame.width * 8, QImage::Format_RGBA64);
    image.setColorSpace(QColorSpace::SRgb);
    QByteArray png; QBuffer buffer(&png);
    if (image.isNull() || !buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "PNG"))
        return fail(QStringLiteral("素材参照图像编码失败。"));
    if (cancelled.load() || remaining() <= 0) return fail(QStringLiteral("素材参照已取消或准备超时。"));
    result.imageSource = QStringLiteral("data:image/png;base64,") + QString::fromLatin1(png.toBase64());
    result.compatibility = std::move(compatibility); result.success = true; return result;
}
} // 命名空间 sceneforge::media
