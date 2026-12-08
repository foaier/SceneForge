#include "sequencemotionbinding.h"
#include "sequencevideoeffectcodec.h"
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonObject>

namespace sceneforge::project {
QString sequenceMotionInputDigest(const EditSequenceDraft& sequence, const QString& clipId,
    const QString& effectId, const QList<SequenceVideoEffect>& effects)
{
    for (const auto& track : sequence.videoTracks) for (const auto& clip : track.clips) if (clip.id == clipId) {
        QList<SequenceVideoEffect> preceding;
        for (const auto& effect : effects) {
            if (effect.id == effectId) {
                // 不含作品路径、版本名或时间线裁点，复制版本和移动片段不改变原素材坐标。
                const QJsonObject input{{"policy",1},{"sha256",clip.source.sha256},{"probeRevisionId",clip.source.probeRevisionId},
                    {"streamIndex",clip.source.streamIndex},{"sourceFrames",clip.sourceFrameCount},{"rateNumerator",clip.sourceRate.numerator},
                    {"rateDenominator",clip.sourceRate.denominator},{"width",sequence.width},{"height",sequence.height},
                    {"preceding",sequenceVideoEffectsJson(preceding)}};
                return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(input).toJson(QJsonDocument::Compact),QCryptographicHash::Sha256).toHex());
            }
            preceding.append(effect);
        }
    }
    return {};
}
bool validateSequenceMotionBindings(const EditSequenceDraft& sequence, QString* error)
{
    if (error) error->clear();
    for (const auto& track : sequence.videoTracks) if (track.visible) for (const auto& clip : track.clips)
        for (const auto& effect : clip.effects) if (effect.enabled && (effect.kind == "stabilize" || effect.kind == "trackedMask")) {
            if (!effect.motion || !validateSequenceMotionTrack(*effect.motion,clip.sourceFrameCount,nullptr)
                || effect.motion->inputDigest != sequenceMotionInputDigest(sequence,clip.id,effect.id,clip.effects)) {
                if (error) *error = QStringLiteral("“%1”的运动分析缺失或来源、画幅、前置效果已变化，请重新分析或关闭此效果。").arg(effect.name);
                return false;
            }
            const auto& result = effect.motion->result;
            const auto locatedEnd = result.observations.last().sourceFrame + (result.complete ? 1 : 0);
            if (effect.firstFrame < effect.motion->firstFrame || effect.endFrame > locatedEnd) {
                if (error) *error = QStringLiteral("“%1”的作用范围包含未分析或跟踪丢失的帧，请缩小范围或重新分析。").arg(effect.name);
                return false;
            }
        }
    return true;
}
}
