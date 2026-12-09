#include "projectcontroller.h"
#include "sequenceaudioautomationplan.h"
#include "sequenceaudioautomationcodec.h"
#include "sequenceaudioeffectcodec.h"
#include "editsequencediff.h"
#include <QCryptographicHash>
#include <QJsonDocument>
#include <algorithm>
#include <stdexcept>

namespace sceneforge::project {
namespace {
const EditSequenceDraft* selected(const ProjectDraft& draft, const QVariantMap& baseline)
{
    const auto id = baseline.value("sequence").toMap().value("versionId").toString();
    for (const auto& sequence : draft.editSequences) if (sequence.versionId == id) return &sequence;
    return nullptr;
}
QString confirmationKey(const QVariantMap& baseline, const QVariantMap& values)
{
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(QJsonObject{
        {"baseline",QJsonObject::fromVariantMap(baseline)},{"values",QJsonObject::fromVariantMap(values)}})
        .toJson(QJsonDocument::Compact),QCryptographicHash::Sha256).toHex());
}
bool plan(const ProjectDraft& draft, const QVariantMap& baseline, const QVariantMap& values,
    EditSequenceDraft* output, QString* error)
{
    const auto* sequence = selected(draft,baseline);
    if (!sequence || values.keys() != QStringList{"effects","envelope","targetId"}
        || values["targetId"].metaType().id() != QMetaType::QString) {
        if (error) *error = QStringLiteral("声音自动化的版本或参数无效。");
        return false;
    }
    try {
        const auto json = QJsonValue::fromVariant(values["envelope"]);
        const auto envelope = json.isNull() ? std::optional<media::AudioEnvelope>{} : readAudioEnvelope(json);
        const auto effects = readSequenceAudioEffects(QJsonValue::fromVariant(values["effects"]));
        return planSequenceAudioAutomation(*sequence,values["targetId"].toString(),envelope,output,error,effects);
    } catch (const std::exception& failure) { if (error) *error = QString::fromUtf8(failure.what()); return false; }
}
}
QVariantMap ProjectController::editSequenceAudioAutomation(const QVariantMap& baseline) const
{
    ProjectInfo info; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline,&info,&draft,&error)) return {{"ready",false},{"error",error}};
    const auto* sequence = selected(draft,baseline);
    if (!sequence) return {{"ready",false},{"error",QStringLiteral("剪辑版本已不存在。")}};
    QVariantList targets;
    for (const auto& track : sequence->audioTracks) {
        targets.append(QVariantMap{{"id",track.id},{"label",track.name + QStringLiteral(" · 整轨")},
            {"kind","track"},{"configured",track.automation.has_value()},
            {"locked",sequence->lockedIds.contains(track.id) || std::any_of(track.clips.cbegin(),track.clips.cend(),
                [&](const auto& clip) { return sequence->lockedIds.contains(clip.id); })},
            {"envelope",audioEnvelopeJson(track.automation.value_or(media::AudioEnvelope{})).toVariantMap()},
            {"effects",sequenceAudioEffectsJson(track.effects).toVariantList()},
            {"basis",QStringLiteral("时间线采样坐标；每秒 48000 个采样。复用偏移 %1 个采样。")
                .arg(track.automation ? track.automation->offsetSamples : 0)}});
        for (const auto& clip : track.clips) {
            const auto anchor = clip.automation ? clip.automation->sourceAnchor : sequenceAudioSourceStart(clip);
            targets.append(QVariantMap{{"id",clip.id},{"label",QStringLiteral("%1 · 片段 %2 · %3 秒起")
                    .arg(track.name,clip.id.left(8)).arg(double(clip.startSample)/48000,0,'f',3)},
                {"kind","clip"},{"configured",clip.automation.has_value()},
                {"locked",sequence->lockedIds.contains(track.id) || sequence->lockedIds.contains(clip.id)},
                {"envelope",audioEnvelopeJson(clip.automation ? clip.automation->envelope : media::AudioEnvelope{}).toVariantMap()},
                {"effects",QVariantList{}},
                {"basis",QStringLiteral("以原素材 %1/%2 秒为零点，每秒 48000 个采样；裁剪、拆分及移动保留此基准。")
                    .arg(anchor.numerator).arg(anchor.denominator)}});
        }
    }
    return {{"ready",true},{"targets",targets}};
}
QVariantMap ProjectController::previewSequenceAudioAutomation(const QVariantMap& baseline, const QVariantMap& values) const
{
    ProjectInfo info; ProjectDraft draft; QString error; EditSequenceDraft result;
    if (!captureEditSequence(baseline,&info,&draft,&error) || !plan(draft,baseline,values,&result,&error))
        return {{"ready",false},{"error",error}};
    const auto* before = selected(draft,baseline);
    return {{"ready",true},{"canApply",result != *before},{"changes",compareSequenceContents(*before,result)},
        {"confirmation",confirmationKey(baseline,values)},{"notices",QStringList{
            QStringLiteral("先处理片段增益与曲线，再混合本轨并处理轨道曲线。居中保留原始左右声道。"),
            QStringLiteral("音量以 dB 编辑；左右平衡 -1 为全左、0 为居中、1 为全右。关键点外保持最近值。"),
            QStringLiteral("淡入和淡出按各自范围线性处理，重叠时相乘。关闭自动化保留参数，清除后重新建立将采用新的时间零点。"),
            QStringLiteral("此处保留浮点动态余量；设备试听会限幅，峰值超限须降低音量。")}}};
}
bool ProjectController::applySequenceAudioAutomation(const QVariantMap& baseline, const QVariantMap& values, const QString& confirmation)
{
    ProjectInfo info; ProjectDraft draft; QString error; EditSequenceDraft result;
    if (!captureEditSequence(baseline,&info,&draft,&error) || !plan(draft,baseline,values,&result,&error)) { setError(error); return false; }
    if (confirmation.isEmpty() || confirmation != confirmationKey(baseline,values) || result == *selected(draft,baseline)) {
        setError(QStringLiteral("声音参数已变化或没有差异，请重新预览并确认。")); return false;
    }
    return commitEditSequence(baseline,result,QStringLiteral("声音自动化已保存，可试听并通过版本历史撤销。"));
}
} // 命名空间 sceneforge::project
