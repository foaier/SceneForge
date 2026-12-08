#include "projectcontroller.h"
#include "sequencecut.h"
#include "sequencemove.h"
#include "editsequencediff.h"
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QHash>

namespace sceneforge::project {
namespace {
const EditSequenceDraft* selected(const ProjectDraft& draft, const QVariantMap& baseline)
{
    const auto version = baseline.value("sequence").toMap().value("versionId").toString();
    for (const auto& sequence : draft.editSequences) if (sequence.versionId == version) return &sequence; return nullptr;
}
QString confirmationKey(const QVariantMap& baseline, const QVariantMap& values)
{
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(QJsonObject{
        {"baseline", QJsonObject::fromVariantMap(baseline)}, {"request", QJsonObject::fromVariantMap(values)}}).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
}
bool plan(const ProjectDraft& draft, const QVariantMap& baseline, const QVariantMap& values, SequenceCutPlan* output, QString* error)
{
    const auto* sequence = selected(draft, baseline);
    bool valid = sequence && values.keys() == QStringList{"firstId", "operation", "position", "secondId"};
    for (const auto& value : values) valid = valid && value.metaType().id() == QMetaType::QString;
    bool ok = false; const auto number = values.value("position").toString().toLongLong(&ok);
    if (!valid || !ok || number < 0 || QString::number(number) != values.value("position").toString()) {
        if (error) *error = QStringLiteral("剪辑参数、位置或版本无效，请重新读取并输入非负整数位置。"); return false;
    }
    return planSequenceCut(*sequence, {values.value("operation").toString(), values.value("firstId").toString(),
        values.value("secondId").toString(), number}, output, error);
}
}
QVariantMap ProjectController::editSequenceCutItems(const QVariantMap& baseline) const
{
    ProjectInfo info; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline, &info, &draft, &error)) return {{"ready", false}, {"error", error}};
    const auto* sequence = selected(draft, baseline);
    if (!sequence) return {{"ready", false}, {"error", QStringLiteral("请先选择剪辑版本。")}};
    QVariantList result; QHash<QString, QPair<qint64, qint64>> ranges;
    for (const auto& track : sequence->videoTracks) for (const auto& clip : track.clips)
        ranges.insert(clip.id, {clip.startFrame, clip.startFrame + sequenceVideoFrameCount(clip, sequence->frameRate)});
    for (const auto& track : sequence->audioTracks) for (const auto& clip : track.clips)
        ranges.insert(clip.id, {clip.startSample, clip.startSample + sequenceAudioSampleCount(clip)});
    for (const auto& track : sequence->graphicTracks) for (const auto& clip : track.clips)
        ranges.insert(clip.id, {media::frameAtBoundary(clip.start, sequence->frameRate), media::frameAtBoundary(clip.end, sequence->frameRate)});
    for (const auto& item : sequenceMoveItems(*sequence)) if (item.kind != "subtitle") result.append(QVariantMap{
        {"id", item.id}, {"parentId", item.parentId}, {"kind", item.kind}, {"label", item.label + " · " + item.position}, {"locked", item.locked},
        {"first", QString::number(ranges.value(item.id).first)}, {"last", QString::number(ranges.value(item.id).second)},
        {"suggested", QString::number(ranges.value(item.id).first + (ranges.value(item.id).second - ranges.value(item.id).first) / 2)}});
    return {{"ready", true}, {"items", result}};
}
QVariantMap ProjectController::previewEditSequenceCut(const QVariantMap& baseline, const QVariantMap& values) const
{
    ProjectInfo info; ProjectDraft draft; QString error; SequenceCutPlan result;
    if (!captureEditSequence(baseline, &info, &draft, &error) || !plan(draft, baseline, values, &result, &error))
        return {{"ready", false}, {"error", error}};
    const auto* original = selected(draft, baseline);
    return {{"ready", true}, {"canApply", result.sequence != *original}, {"notices", result.notices},
        {"changes", compareSequenceContents(*original, result.sequence)}, {"confirmation", confirmationKey(baseline, values)}};
}
bool ProjectController::applyEditSequenceCut(const QVariantMap& baseline, const QVariantMap& values, const QString& confirmation)
{
    ProjectInfo info; ProjectDraft draft; QString error; SequenceCutPlan result;
    if (!captureEditSequence(baseline, &info, &draft, &error) || !plan(draft, baseline, values, &result, &error)) { setError(error); return false; }
    if (confirmation.isEmpty() || confirmation != confirmationKey(baseline, values) || result.sequence == *selected(draft, baseline)) {
        setError(QStringLiteral("剪辑范围已变化或没有可应用的差异，请重新预览并确认。")); return false;
    }
    return commitEditSequence(baseline, result.sequence, QStringLiteral("拆分／拼接操作已保存，可从剪辑历史整体撤销。"));
}
}
