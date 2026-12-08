#include "projectcontroller.h"
#include "sequenceassembly.h"
#include "editsequencediff.h"
#include "sequencemove.h"
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonObject>

namespace sceneforge::project {
namespace {
const EditSequenceDraft* selected(const ProjectDraft& draft, const QVariantMap& baseline)
{
    const auto version = baseline.value("sequence").toMap().value("versionId").toString();
    for (const auto& sequence : draft.editSequences) if (sequence.versionId == version) return &sequence;
    return nullptr;
}
QString confirmationKey(const QVariantMap& baseline, const QVariantMap& values)
{
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(QJsonObject{
        {"baseline", QJsonObject::fromVariantMap(baseline)}, {"request", QJsonObject::fromVariantMap(values)}}).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
}
bool plan(const ProjectDraft& draft, const QVariantMap& baseline, const QVariantMap& values, SequenceAssemblyPlan* output, QString* error)
{
    const auto* sequence = selected(draft, baseline);
    const auto fail = [&] { if (error) *error = QStringLiteral("片段组装参数无效，请重新读取并输入非负整数位置和正整数长度。"); return false; };
    if (!sequence || values.keys() != QStringList{"length", "operation", "position", "preserveDuration", "rippleIds", "sourceId", "sourceOffset", "targetId", "targetTrackId"}) return fail();
    for (const auto* key : {"operation", "sourceId", "targetTrackId", "targetId", "sourceOffset", "length", "position"})
        if (values.value(key).metaType().id() != QMetaType::QString) return fail();
    if (values.value("preserveDuration").metaType().id() != QMetaType::Bool) return fail();
    const auto listType = values.value("rippleIds").metaType().id();
    if (listType != QMetaType::QVariantList && listType != QMetaType::QStringList) return fail();
    SequenceAssemblyRequest request; request.operation = values.value("operation").toString();
    request.sourceId = values.value("sourceId").toString(); request.targetTrackId = values.value("targetTrackId").toString();
    request.targetId = values.value("targetId").toString(); request.preserveDuration = values.value("preserveDuration").toBool();
    for (const auto& id : values.value("rippleIds").toList()) {
        if (id.metaType().id() != QMetaType::QString) return fail(); request.rippleIds.append(id.toString());
    }
    const auto number = [&](const char* key, qint64* target) {
        bool ok = false; const auto text = values.value(key).toString(); const auto parsed = text.toLongLong(&ok);
        if (!ok || parsed < 0 || QString::number(parsed) != text) return false; *target = parsed; return true;
    };
    if (!number("sourceOffset", &request.sourceOffset) || !number("length", &request.length) || !number("position", &request.position)) return fail();
    return planSequenceAssembly(*sequence, request, output, error);
}
}
QVariantMap ProjectController::editSequenceAssemblyItems(const QVariantMap& baseline) const
{
    ProjectInfo info; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline, &info, &draft, &error)) return {{"ready", false}, {"error", error}};
    const auto* sequence = selected(draft, baseline);
    if (!sequence) return {{"ready", false}, {"error", QStringLiteral("请先选择剪辑版本。")}};
    auto report = editSequenceCutItems(baseline); if (!report.value("ready").toBool()) return report;
    QVariantList tracks, ripple;
    const auto add = [&](const auto& values, const QString& kind, const QString& label) {
        for (const auto& track : values) {
            const QVariantMap item{{"id", track.id}, {"kind", kind}, {"label", label + " · " + track.name}, {"locked", sequence->lockedIds.contains(track.id)}};
            tracks.append(item); ripple.append(item);
        }
    };
    add(sequence->videoTracks, "video", QStringLiteral("画面")); add(sequence->audioTracks, "audio", QStringLiteral("声音"));
    add(sequence->graphicTracks, "graphic", QStringLiteral("图形／图片"));
    for (const auto& item : sequenceMoveItems(*sequence)) if (item.kind == "subtitle")
        ripple.append(QVariantMap{{"id", item.id}, {"kind", item.kind}, {"label", item.label}, {"locked", item.locked}});
    report.insert("tracks", tracks); report.insert("ripple", ripple); return report;
}
QVariantMap ProjectController::previewEditSequenceAssembly(const QVariantMap& baseline, const QVariantMap& values) const
{
    ProjectInfo info; ProjectDraft draft; QString error; SequenceAssemblyPlan result;
    if (!captureEditSequence(baseline, &info, &draft, &error) || !plan(draft, baseline, values, &result, &error))
        return {{"ready", false}, {"error", error}};
    const auto* original = selected(draft, baseline);
    return {{"ready", true}, {"canApply", result.sequence != *original}, {"notices", result.notices},
        {"changes", compareSequenceContents(*original, result.sequence)}, {"confirmation", confirmationKey(baseline, values)}};
}
bool ProjectController::applyEditSequenceAssembly(const QVariantMap& baseline, const QVariantMap& values, const QString& confirmation)
{
    ProjectInfo info; ProjectDraft draft; QString error; SequenceAssemblyPlan result;
    if (!captureEditSequence(baseline, &info, &draft, &error) || !plan(draft, baseline, values, &result, &error)) { setError(error); return false; }
    if (confirmation.isEmpty() || confirmation != confirmationKey(baseline, values) || result.sequence == *selected(draft, baseline)) {
        setError(QStringLiteral("片段组装范围已变化或没有差异，请重新预览并确认。")); return false;
    }
    return commitEditSequence(baseline, result.sequence, QStringLiteral("片段组装已保存，可从剪辑历史整体撤销。"));
}
}
