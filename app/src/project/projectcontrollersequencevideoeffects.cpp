#include "projectcontroller.h"
#include "sequencevideoeffectplan.h"
#include "sequencevideoeffectcodec.h"
#include "editsequencediff.h"
#include "sequencemotionbinding.h"
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>
#include <stdexcept>

namespace sceneforge::project {
namespace {
const EditSequenceDraft* selected(const ProjectDraft& draft, const QVariantMap& baseline)
{
    const auto id = baseline.value("sequence").toMap().value("versionId").toString();
    for (const auto& sequence : draft.editSequences) if (sequence.versionId == id) return &sequence;
    return nullptr;
}
QString confirmationKey(const QVariantMap& baseline, const QVariantMap& request)
{
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(QJsonObject{
        {"baseline", QJsonObject::fromVariantMap(baseline)}, {"request", QJsonObject::fromVariantMap(request)}})
        .toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
}
bool plan(const ProjectDraft& draft, const QVariantMap& baseline, const QVariantMap& values, EditSequenceDraft* output, QString* error)
{
    const auto* sequence = selected(draft, baseline);
    if (!sequence || values.keys() != QStringList{"clipId", "effects"} || values["clipId"].metaType().id() != QMetaType::QString) {
        if (error) *error = QStringLiteral("画面效果的版本或参数无效。"); return false;
    }
    try {
        return planSequenceVideoEffects(*sequence, values["clipId"].toString(),
            readSequenceVideoEffects(QJsonValue::fromVariant(values["effects"])), output, error);
    } catch (const std::exception& failure) { if (error) *error = QString::fromUtf8(failure.what()); return false; }
}
}
QVariantMap ProjectController::editSequenceVideoEffects(const QVariantMap& baseline) const
{
    ProjectInfo info; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline, &info, &draft, &error)) return {{"ready", false}, {"error", error}};
    const auto* sequence = selected(draft, baseline);
    if (!sequence) return {{"ready", false}, {"error", QStringLiteral("剪辑版本已不存在。")}};
    QVariantList clips;
    for (const auto& track : sequence->videoTracks) for (const auto& clip : track.clips)
        clips.append(QVariantMap{{"id", clip.id}, {"label", QStringLiteral("%1 · 第 %2 帧起 · %3").arg(track.name).arg(clip.startFrame).arg(clip.id.left(8))},
            {"sourceFrames", clip.sourceFrameCount}, {"sourceIn", clip.sourceIn}, {"sourceOut", clip.sourceOut},
            {"sourceRateNumerator", clip.sourceRate.numerator}, {"sourceRateDenominator", clip.sourceRate.denominator},
            {"locked", sequence->lockedIds.contains(track.id) || sequence->lockedIds.contains(clip.id)},
            {"effects", sequenceVideoEffectsJson(clip.effects).toVariantList()}});
    QVariantMap specs;
    for (const auto* kind : {"transform", "crop", "composite", "colorGrade", "mask", "chromaKey", "blur", "sharpen", "grain", "style", "stabilize", "trackedMask"}) {
        QVariantList entries; const auto definitions = sequenceEffectParameterSpecs(QString::fromLatin1(kind));
        for (auto it = definitions.begin(); it != definitions.end(); ++it)
            entries.append(QVariantMap{{"key", it.key()}, {"label", it->label}, {"minimum", it->minimum}, {"maximum", it->maximum}, {"initial", it->initial}});
        specs.insert(QString::fromLatin1(kind), entries);
    }
    return {{"ready", true}, {"clips", clips}, {"specs", specs}};
}
QVariantMap ProjectController::newEditSequenceVideoEffect(const QVariantMap& baseline, const QString& clipId, const QString& kind) const
{
    ProjectInfo info; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline, &info, &draft, &error)) return {{"ready", false}, {"error", error}};
    const auto* sequence = selected(draft, baseline);
    if (sequence && !sequenceEffectParameterSpecs(kind).isEmpty()) for (const auto& track : sequence->videoTracks)
        for (const auto& clip : track.clips) if (clip.id == clipId) {
            const auto effect = defaultSequenceVideoEffect(kind, clip.sourceFrameCount, QUuid::createUuid().toString(QUuid::WithoutBraces));
            return {{"ready", true}, {"effect", sequenceVideoEffectsJson({effect}).first().toObject().toVariantMap()}};
        }
    return {{"ready", false}, {"error", QStringLiteral("请先选择有效画面片段与效果类型。")}};
}
QVariantMap ProjectController::previewEditSequenceVideoEffects(const QVariantMap& baseline, const QVariantMap& values) const
{
    ProjectInfo info; ProjectDraft draft; QString error; EditSequenceDraft result;
    if (!captureEditSequence(baseline, &info, &draft, &error) || !plan(draft, baseline, values, &result, &error))
        return {{"ready", false}, {"error", error}};
    const auto* before = selected(draft, baseline);
    QString motionError; validateSequenceMotionBindings(result, &motionError);
    return {{"ready", true}, {"canApply", result != *before}, {"changes", compareSequenceContents(*before, result)},
        {"motionWarning", motionError},
        {"confirmation", confirmationKey(baseline, values)}, {"notices", QStringList{
            QStringLiteral("按列表顺序处理效果；原素材、原生取样位置、片段长度及声音保持。"),
            QStringLiteral("作用范围与关键帧使用原素材帧号，终点不含；拆分和移动保留动画与素材的对应。"),
            QStringLiteral("固定值仅在没有关键帧时使用；关键帧区间外保持最近值，区间内采用左端关键帧的插值。"),
            QStringLiteral("画面效果可能改变角色外观或作品视觉基调，请对照创作圣经检查；此提示不代表已经自动识别外观差异。"),
            QStringLiteral("效果作用时，适配产生的黑边变为透明；裁切到空画面或缩放到零会显露下层。关闭全部效果可恢复原显示。")}}};
}
bool ProjectController::applyEditSequenceVideoEffects(const QVariantMap& baseline, const QVariantMap& values, const QString& confirmation)
{
    ProjectInfo info; ProjectDraft draft; QString error; EditSequenceDraft result;
    if (!captureEditSequence(baseline, &info, &draft, &error) || !plan(draft, baseline, values, &result, &error)) { setError(error); return false; }
    if (confirmation.isEmpty() || confirmation != confirmationKey(baseline, values) || result == *selected(draft, baseline)) {
        setError(QStringLiteral("效果参数已变化或没有差异，请重新预览影响并确认。")); return false;
    }
    return commitEditSequence(baseline, result, QStringLiteral("画面效果已保存，可预览中间帧或从历史撤销。"));
}
} // 命名空间 sceneforge::project
