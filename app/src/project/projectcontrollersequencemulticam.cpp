#include "projectcontroller.h"
#include "sequencemulticamplan.h"
#include "sequencemulticam.h"
#include "editsequencediff.h"
#include "sequencemove.h"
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
QString confirmationKey(const QVariantMap& baseline, const QVariantMap& values)
{
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(QJsonObject{
        {"baseline", QJsonObject::fromVariantMap(baseline)}, {"request", QJsonObject::fromVariantMap(values)},
        {"purpose", "sequence-multicam"}}).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
}
bool plan(const ProjectDraft& draft, const QVariantMap& baseline, const QVariantMap& values, SequenceMulticamPlan* result, QString* error)
{
    const auto fail = [&] { if (error) *error = QStringLiteral("多机位字段或类型无效；位置须为非负整数帧。"); return false; };
    const auto* sequence = selected(draft, baseline);
    if (!sequence || values.keys() != QStringList{"audioId", "cameraId", "cameraIds", "endFrame", "firstFrame", "groupId", "name", "operation", "syncGroupId"}) return fail();
    for (const auto* key : {"audioId", "cameraId", "endFrame", "firstFrame", "groupId", "name", "operation", "syncGroupId"})
        if (values.value(key).metaType().id() != QMetaType::QString) return fail();
    const auto type = values.value("cameraIds").metaType().id();
    if (type != QMetaType::QStringList && type != QMetaType::QVariantList) return fail();
    SequenceMulticamRequest request{values.value("operation").toString(), values.value("groupId").toString(), values.value("name").toString(),
        values.value("syncGroupId").toString(), values.value("audioId").toString(), {}, values.value("cameraId").toString()};
    for (const auto& value : values.value("cameraIds").toList()) {
        if (value.metaType().id() != QMetaType::QString) return fail(); request.cameraIds.append(value.toString());
    }
    const auto number = [&](const char* key, qint64* target) {
        bool ok = false; const auto text = values.value(key).toString(); const auto parsed = text.toLongLong(&ok);
        if (!ok || parsed < 0 || QString::number(parsed) != text) return false; *target = parsed; return true;
    };
    if (!number("firstFrame", &request.firstFrame) || !number("endFrame", &request.endFrame)) return fail();
    return planSequenceMulticam(*sequence, request, result, error);
}
}
QVariantMap ProjectController::editSequenceMulticam(const QVariantMap& baseline) const
{
    ProjectInfo info; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline, &info, &draft, &error)) return {{"ready", false}, {"error", error}};
    const auto* sequence = selected(draft, baseline);
    if (!sequence) return {{"ready", false}, {"error", QStringLiteral("请选择剪辑版本。")}};
    QVariantList cameras, sounds, groups, syncGroups; QMap<QString, QString> labels;
    for (const auto& item : sequenceMoveItems(*sequence)) labels.insert(item.id, item.label);
    const auto itemRow = [&](const QString& id) { return QVariantMap{{"id", id}, {"label", labels.value(id, QStringLiteral("已删除的来源"))}}; };
    for (const auto& track : sequence->videoTracks) for (const auto& clip : track.clips) if (!clip.multicam) cameras.append(itemRow(clip.id));
    for (const auto& track : sequence->audioTracks) for (const auto& clip : track.clips) sounds.append(itemRow(clip.id));
    for (const auto& group : sequence->syncGroups) {
        QStringList ids; for (const auto& member : group.members) ids.append(member.contentId);
        syncGroups.append(QVariantMap{{"id", group.id}, {"name", group.name}, {"memberIds", ids}});
    }
    const auto rows = [&](const QList<SequenceSyncState>& states) {
        QVariantList result;
        for (const auto& state : states) { auto row = itemRow(state.contentId); row.insert("status", state.status); row.insert("message", state.message); result.append(row); }
        return result;
    };
    for (const auto& group : sequence->multicamGroups) {
        const auto state = sequenceMulticamState(*sequence, group);
        groups.append(QVariantMap{{"id", group.id}, {"name", group.name}, {"syncGroupId", group.syncGroupId},
            {"audioId", group.audioId}, {"cameraIds", group.cameraIds}, {"outputTrackId", group.outputTrackId},
            {"ready", state.ready}, {"message", state.message}, {"firstFrame", QString::number(state.firstFrame)},
            {"endFrame", QString::number(state.endFrame)}, {"sources", rows(state.sources)}, {"output", rows(state.output)}});
    }
    return {{"ready", true}, {"groups", groups}, {"cameras", cameras}, {"sounds", sounds}, {"syncGroups", syncGroups}};
}
QVariantMap ProjectController::previewEditSequenceMulticam(const QVariantMap& baseline, const QVariantMap& values) const
{
    ProjectInfo info; ProjectDraft draft; QString error; SequenceMulticamPlan result;
    if (!captureEditSequence(baseline, &info, &draft, &error) || !plan(draft, baseline, values, &result, &error))
        return {{"ready", false}, {"error", error}};
    const auto* original = selected(draft, baseline);
    return {{"ready", true}, {"canApply", result.sequence != *original}, {"notices", result.notices},
        {"changes", compareSequenceContents(*original, result.sequence)}, {"confirmation", confirmationKey(baseline, values)}};
}
bool ProjectController::applyEditSequenceMulticam(const QVariantMap& baseline, const QVariantMap& values, const QString& confirmation)
{
    ProjectInfo info; ProjectDraft draft; QString error; SequenceMulticamPlan result;
    if (!captureEditSequence(baseline, &info, &draft, &error) || !plan(draft, baseline, values, &result, &error)) { setError(error); return false; }
    if (confirmation.isEmpty() || confirmation != confirmationKey(baseline, values) || result.sequence == *selected(draft, baseline)) {
        setError(QStringLiteral("多机位范围已变化或没有差异，请重新预览并确认。")); return false;
    }
    return commitEditSequence(baseline, result.sequence, QStringLiteral("多机位编辑已保存，可从剪辑历史整体撤销。"));
}
} // 命名空间 sceneforge::project
