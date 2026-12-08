#include "projectcontroller.h"
#include "sequencemove.h"
#include <QCryptographicHash>
#include <QJsonArray>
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
QString confirmationKey(const QVariantMap& baseline, const QStringList& ids, const QString& offset)
{
    // 确认绑定完整旧快照、选择范围和位移；参数改变或重开作品后不能复用旧预览。
    const QJsonObject request{{"baseline", QJsonObject::fromVariantMap(baseline)},
        {"ids", QJsonArray::fromStringList(ids)}, {"offset", offset}};
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(request).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
}
bool plan(const ProjectDraft& draft, const QVariantMap& baseline, const QStringList& ids, const QString& offset,
    SequenceMovePlan* output, QString* error)
{
    const auto* sequence = selected(draft, baseline); bool ok = false;
    const auto frames = offset.toLongLong(&ok);
    if (!sequence || !ok || QString::number(frames) != offset) {
        if (error) *error = QStringLiteral("请选择有效版本并输入整数帧位移，例如 25 或 -25。"); return false;
    }
    return planSequenceMove(*sequence, ids, frames, output, error);
}
}
QVariantMap ProjectController::editSequenceMoveItems(const QVariantMap& baseline) const
{
    ProjectInfo info; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline, &info, &draft, &error)) return {{"ready", false}, {"error", error}};
    const auto* sequence = selected(draft, baseline);
    if (!sequence) return {{"ready", false}, {"error", QStringLiteral("请先选择剪辑版本。")}};
    QVariantList items;
    for (const auto& item : sequenceMoveItems(*sequence)) items.append(QVariantMap{
        {"id", item.id}, {"parentId", item.parentId}, {"label", item.label}, {"kind", item.kind},
        {"position", item.position}, {"locked", item.locked}});
    return {{"ready", true}, {"items", items}};
}
QVariantMap ProjectController::previewEditSequenceMove(const QVariantMap& baseline, const QStringList& ids, const QString& offset) const
{
    ProjectInfo info; ProjectDraft draft; QString error; SequenceMovePlan result;
    if (!captureEditSequence(baseline, &info, &draft, &error) || !plan(draft, baseline, ids, offset, &result, &error))
        return {{"ready", false}, {"error", error}};
    QVariantList changes;
    for (const auto& change : result.changes) changes.append(QVariantMap{{"id", change.id}, {"label", change.label},
        {"before", change.before}, {"after", change.after}, {"skipped", change.skipped}});
    return {{"ready", true}, {"canApply", result.moved > 0}, {"changes", changes}, {"notices", result.notices},
        {"moved", result.moved}, {"skipped", result.skipped}, {"confirmation", confirmationKey(baseline, ids, offset)}};
}
bool ProjectController::applyEditSequenceMove(const QVariantMap& baseline, const QStringList& ids,
    const QString& offset, const QString& confirmation)
{
    ProjectInfo info; ProjectDraft draft; QString error; SequenceMovePlan result;
    if (!captureEditSequence(baseline, &info, &draft, &error) || !plan(draft, baseline, ids, offset, &result, &error)) {
        setError(error); return false;
    }
    if (!result.moved || confirmation.isEmpty() || confirmation != confirmationKey(baseline, ids, offset)) {
        setError(QStringLiteral("没有可移动的内容，或预览范围已改变；请重新检查影响并确认。")); return false;
    }
    return commitEditSequence(baseline, result.sequence, QStringLiteral("已移动 %1 项，受锁定或同步组保护的 %2 项保持原位；可整体撤销本次移动。")
        .arg(result.moved).arg(result.skipped));
}
}
