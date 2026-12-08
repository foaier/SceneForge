#include "projectcontroller.h"
#include "sequenceproduction.h"
#include "editsequencediff.h"
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonObject>

namespace sceneforge::project {
namespace {
const EditSequenceDraft* selected(const ProjectDraft& draft, const QVariantMap& baseline)
{
    const auto id = baseline.value("sequence").toMap().value("versionId").toString();
    for (const auto& sequence : draft.editSequences) if (sequence.versionId == id) return &sequence;
    return nullptr;
}
QString confirmationKey(const QVariantMap& baseline, const QString& record, const QVariantMap& values)
{
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(QJsonObject{{"baseline", QJsonObject::fromVariantMap(baseline)},
        {"recordId", record}, {"values", QJsonObject::fromVariantMap(values)}}).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
}
}
QVariantMap ProjectController::editSequenceProduction(const QVariantMap& baseline) const
{
    ProjectInfo info; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline, &info, &draft, &error)) return {{"ready", false}, {"error", error}};
    const auto* sequence = selected(draft, baseline);
    return sequence ? sequenceProductionReport(draft, *sequence) : QVariantMap{{"ready", false}, {"error", QStringLiteral("请选择剪辑版本。")}};
}
QVariantMap ProjectController::previewEditSequenceProduction(const QVariantMap& baseline, const QString& recordId, const QVariantMap& values) const
{
    ProjectInfo info; ProjectDraft draft; QString error; EditSequenceDraft result; QStringList notices;
    if (!captureEditSequence(baseline, &info, &draft, &error)) return {{"ready", false}, {"error", error}};
    const auto* original = selected(draft, baseline);
    if (!original || !planSequenceProduction(draft, *original, recordId, values, &result, &notices, &error))
        return {{"ready", false}, {"error", error.isEmpty() ? QStringLiteral("请选择有效剪辑版本。") : error}};
    return {{"ready", true}, {"canApply", result != *original}, {"notices", notices}, {"changes", compareSequenceContents(*original, result)},
        {"confirmation", confirmationKey(baseline, recordId, values)}};
}
bool ProjectController::applyEditSequenceProduction(const QVariantMap& baseline, const QString& recordId, const QVariantMap& values, const QString& confirmation)
{
    ProjectInfo info; ProjectDraft draft; QString error; EditSequenceDraft result; QStringList notices;
    if (!captureEditSequence(baseline, &info, &draft, &error)) { setError(error); return false; }
    const auto* original = selected(draft, baseline);
    if (!original || !planSequenceProduction(draft, *original, recordId, values, &result, &notices, &error)) {
        setError(error.isEmpty() ? QStringLiteral("请选择有效剪辑版本。") : error); return false;
    }
    if (confirmation.isEmpty() || confirmation != confirmationKey(baseline, recordId, values) || result == *original) {
        setError(QStringLiteral("制作状态或依据已变化，或没有差异，请重新预览并确认。")); return false;
    }
    return commitEditSequence(baseline, result, QStringLiteral("制作状态已保存，可从剪辑历史撤销。"));
}
} // 命名空间 sceneforge::project
