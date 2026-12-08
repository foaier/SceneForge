#include "projectcontroller.h"
#include "sequencesyncplan.h"
#include "sequencesync.h"
#include "sequencemove.h"
#include "editsequencediff.h"
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonObject>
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
        {"baseline", QJsonObject::fromVariantMap(baseline)}, {"request", QJsonObject::fromVariantMap(values)}}).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
}
bool plan(const ProjectDraft& draft, const QVariantMap& baseline, const QVariantMap& values, SequenceSyncPlan* result, QString* error)
{
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    const auto* sequence = selected(draft, baseline);
    if (!sequence || values.keys() != QStringList{"groupId", "memberIds", "name", "operation", "referenceId"})
        return fail(QStringLiteral("同步参数或版本无效，请重新读取。"));
    for (const auto* key : {"groupId", "name", "operation", "referenceId"})
        if (values.value(key).metaType().id() != QMetaType::QString) return fail(QStringLiteral("同步字段类型无效。"));
    const auto type = values.value("memberIds").metaType().id();
    if (type != QMetaType::QStringList && type != QMetaType::QVariantList) return fail(QStringLiteral("同步成员范围无效。"));
    SequenceSyncRequest request{values.value("operation").toString(), values.value("groupId").toString(),
        values.value("name").toString(), values.value("referenceId").toString(), {}};
    for (const auto& value : values.value("memberIds").toList()) {
        if (value.metaType().id() != QMetaType::QString) return fail(QStringLiteral("同步成员身份无效。")); request.memberIds.append(value.toString());
    }
    return planSequenceSynchronization(*sequence, request, result, error);
}
}
QVariantMap ProjectController::editSequenceSynchronization(const QVariantMap& baseline) const
{
    ProjectInfo info; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline, &info, &draft, &error)) return {{"ready", false}, {"error", error}};
    const auto* sequence = selected(draft, baseline);
    if (!sequence) return {{"ready", false}, {"error", QStringLiteral("请选择剪辑版本。")}};
    try {
        QVariantList items, groups; QMap<QString, QString> labels;
        for (const auto& item : sequenceMoveItems(*sequence)) {
            labels.insert(item.id, item.label);
            items.append(QVariantMap{{"id", item.id}, {"label", item.label}, {"position", item.position}, {"locked", item.locked}});
        }
        for (const auto& group : sequence->syncGroups) {
            QVariantList members;
            for (const auto& state : sequenceSyncStates(*sequence, group)) members.append(QVariantMap{
                {"id", state.contentId}, {"label", labels.value(state.contentId, QStringLiteral("已删除的成员"))},
                {"status", state.status}, {"message", state.message}, {"reference", state.contentId == group.referenceId}});
            groups.append(QVariantMap{{"id", group.id}, {"name", group.name}, {"referenceId", group.referenceId},
                {"linked", group.linked}, {"members", members}});
        }
        return {{"ready", true}, {"items", items}, {"groups", groups}};
    } catch (const std::exception&) { return {{"ready", false}, {"error", QStringLiteral("同步时间超出支持精度，请保留作品并检查基准。")}}; }
}
QVariantMap ProjectController::previewEditSequenceSynchronization(const QVariantMap& baseline, const QVariantMap& values) const
{
    ProjectInfo info; ProjectDraft draft; QString error; SequenceSyncPlan result;
    if (!captureEditSequence(baseline, &info, &draft, &error) || !plan(draft, baseline, values, &result, &error))
        return {{"ready", false}, {"error", error}};
    const auto* original = selected(draft, baseline);
    return {{"ready", true}, {"canApply", result.sequence != *original}, {"notices", result.notices},
        {"changes", compareSequenceContents(*original, result.sequence)}, {"confirmation", confirmationKey(baseline, values)}};
}
bool ProjectController::applyEditSequenceSynchronization(const QVariantMap& baseline, const QVariantMap& values, const QString& confirmation)
{
    ProjectInfo info; ProjectDraft draft; QString error; SequenceSyncPlan result;
    if (!captureEditSequence(baseline, &info, &draft, &error) || !plan(draft, baseline, values, &result, &error)) { setError(error); return false; }
    if (confirmation.isEmpty() || confirmation != confirmationKey(baseline, values) || result.sequence == *selected(draft, baseline)) {
        setError(QStringLiteral("同步参数已变化或没有差异，请重新预览并确认。")); return false;
    }
    return commitEditSequence(baseline, result.sequence, QStringLiteral("同步操作已保存，可从剪辑历史整体撤销。"));
}
}
