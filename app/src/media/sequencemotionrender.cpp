#include "sequencemotionrender.h"
#include "framemotionanalysis.h"
#include "sequencemltvideograph.h"
#include <QColorSpace>
#include <exception>

namespace sceneforge::media {
bool analyzeSequenceMotion(const SequenceMotionRequest& request, std::shared_ptr<std::atomic_bool> cancelled,
    SequenceMotionResult* output, QString* error)
{
    if (error) error->clear();
    const auto fail = [&](const QString& text) { if (error) *error = text; return false; };
    if (!output || !cancelled || !validateSequenceMotionRequest(request, error)) return false;
    try {
        SequenceMltVideoGraph graph;
        if (!graph.prepare(request.snapshot, cancelled, error, request.displaySize)) return false;
        const auto& clip = request.snapshot.sequence.videoTracks[0].clips[0];
        const auto count = clip.sourceOut - clip.sourceIn;
        if (graph.frameCount() != count) return fail(QStringLiteral("分析图的实际帧数与原素材范围不一致。"));
        FrameMotionAnalysis analysis; SequenceMotionResult result; result.algorithm = sequenceMotionAlgorithm(request.settings.kind);
        for (qint64 offset = 0; offset < count; ++offset) {
            if (cancelled->load()) return fail(QStringLiteral("运动分析已取消，未发布部分结果。"));
            SequenceVideoFrame frame;
            if (!graph.readFrame(offset, &frame, error)) return false;
            if (frame.position != offset || frame.width != request.displaySize.width() || frame.height != request.displaySize.height()
                || frame.rgba64.size() != qint64(frame.width) * frame.height * 8)
                return fail(QStringLiteral("运动分析输入帧的身份或尺寸不符。"));
            static_assert(Q_BYTE_ORDER == Q_LITTLE_ENDIAN);
            QImage image(reinterpret_cast<const uchar*>(frame.rgba64.constData()), frame.width, frame.height, frame.width * 8, QImage::Format_RGBA64);
            image.setColorSpace(QColorSpace::SRgb); FrameMotionObservation observation;
            const bool analyzed = offset == 0
                ? analysis.initialize(image, clip.sourceIn, request.settings, &observation, error, cancelled.get())
                : analysis.advance(image, clip.sourceIn + offset, &observation, error, cancelled.get());
            if (!analyzed) return false;
            result.observations.append(observation);
            if (!observation.located) break;
        }
        if (!graph.finish(error)) return false;
        if (cancelled->load()) return fail(QStringLiteral("运动分析已取消，未采用返回结果。"));
        result.complete = result.observations.size() == count && result.observations.last().located;
        *output = std::move(result); return true;
    } catch (const std::exception&) { return fail(QStringLiteral("运动分析失败，未采用部分结果。")); }
}
}
