#include "sequenceproduction.h"
#include <QUuid>
#include <algorithm>

namespace sceneforge::project {
namespace {
const SequenceProductionRecord* recordOf(const EditSequenceDraft& sequence, const QString& id)
{ for (const auto& record : sequence.productionRecords) if (record.id == id) return &record; return nullptr; }
QString targetKey(const SequenceProductionRecord& record)
{ return record.episodeId + '/' + record.targetKind + '/' + record.targetId; }
}
QVariantMap sequenceProductionReport(const ProjectDraft& draft, const EditSequenceDraft& sequence)
{
    auto targets = sequenceProductionTargets(draft, sequence); const auto materials = sequenceProductionMaterials(draft);
    const auto timeline = sequenceProductionTimelineDigest(sequence);
    QVariantList records; qsizetype needsShot = 0, completed = 0, review = 0;
    for (const auto& record : sequence.productionRecords) {
        auto origin = sequenceProductionTarget(draft, record.episodeId, record.targetKind, record.targetId);
        const bool missing = origin.isEmpty(); const auto key = targetKey(record);
        if (!missing) origin.insert("key", key);
        for (auto& entry : targets) {
            auto item = entry.toMap();
            if (item.value("kind") == record.targetKind && item.value("id") == record.targetId) { item.insert("key", key); entry = item; }
        }
        if (std::none_of(targets.cbegin(), targets.cend(), [&](const auto& entry) { return entry.toMap().value("key") == key; }))
            targets.append(missing ? QVariantMap{{"key", key}, {"episodeId", record.episodeId}, {"kind", record.targetKind},
                {"id", record.targetId}, {"name", record.targetName}, {"label", record.targetName + QStringLiteral("（来源已缺失）")}, {"available", false}} : origin);
        QVariantList replacements; bool materialIssue = false;
        for (const auto& material : record.replacements) {
            const auto materialKey = sequenceProductionMaterialKey(material);
            QVariantMap current;
            for (const auto& entry : materials) if (entry.toMap().value("key") == materialKey) { current = entry.toMap(); break; }
            const auto state = current.isEmpty() ? QStringLiteral("missing") : current.value("sha256") != material.sha256 ? QStringLiteral("changed") : QStringLiteral("registered");
            materialIssue = materialIssue || state != "registered";
            replacements.append(QVariantMap{{"key", materialKey}, {"name", material.name}, {"state", state}, {"rights", current.value("rights")},
                {"message", state == "missing" ? QStringLiteral("原登记已缺失") : state == "changed" ? QStringLiteral("来源摘要已改变") : QStringLiteral("登记可定位；未核验实际文件")}});
        }
        const bool changed = !missing && record.basisDigest != sequenceProductionBasis(draft, sequence, record.episodeId, record.targetKind, record.targetId, timeline);
        const bool needsReview = missing || changed || materialIssue;
        needsShot += record.status == "needs_shot" ? 1 : 0;
        completed += record.status == "complete" && !needsReview ? 1 : 0;
        review += needsReview ? 1 : 0;
        records.append(QVariantMap{{"id", record.id}, {"targetKey", key}, {"targetName", record.targetName},
            {"label", missing ? record.targetName + QStringLiteral("（来源缺失）") : origin.value("label").toString()},
            {"status", record.status}, {"statusName", sequenceProductionStatusName(record.status)}, {"note", record.note},
            {"missing", missing}, {"changed", changed}, {"needsReview", needsReview}, {"replacements", replacements},
            {"message", missing ? QStringLiteral("原场次或镜头已缺失，保留记录；同名内容不会自动接替。")
                : changed ? QStringLiteral("剪辑内容或选定来源在标记后发生变化，请重新核对。")
                : materialIssue ? QStringLiteral("替代素材登记缺失或改变，请重新选择或移除。") : QStringLiteral("当前记录与标记时依据一致；不代表质量或素材文件已验收。")}});
    }
    return {{"ready", true}, {"targets", targets}, {"materials", materials}, {"records", records},
        {"needsShot", needsShot}, {"completed", completed}, {"needsReview", review}};
}
bool planSequenceProduction(const ProjectDraft& draft, const EditSequenceDraft& sequence, const QString& recordId,
    const QVariantMap& values, EditSequenceDraft* output, QStringList* notices, QString* error)
{
    if (error) error->clear();
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    if (!output || !notices || !validateEditSequence(sequence, error)) return false;
    if (values.keys() != QStringList{"note", "operation", "replacementKeys", "status", "targetKey"}) return fail(QStringLiteral("制作状态字段无效，请重新读取。"));
    for (const auto* key : {"note", "operation", "status", "targetKey"}) if (values.value(key).metaType().id() != QMetaType::QString)
        return fail(QStringLiteral("制作状态文本类型无效。"));
    if (values.value("replacementKeys").metaType().id() != QMetaType::QStringList && values.value("replacementKeys").metaType().id() != QMetaType::QVariantList)
        return fail(QStringLiteral("替代素材选择无效。"));
    const auto* existing = recordOf(sequence, recordId);
    if (!recordId.isEmpty() && !existing) return fail(QStringLiteral("原制作状态已不存在。"));
    auto result = sequence; QStringList warnings;
    if (values.value("operation") == "remove") {
        if (!existing || !values.value("note").toString().isEmpty() || !values.value("status").toString().isEmpty()
            || !values.value("targetKey").toString().isEmpty() || !values.value("replacementKeys").toList().isEmpty())
            return fail(QStringLiteral("删除制作状态的范围无效。"));
        result.productionRecords.removeIf([&](const auto& record) { return record.id == recordId; });
        warnings.append(QStringLiteral("删除本版本的状态及替代素材记录，不删除原场次、镜头或素材；可撤销。"));
    } else if (values.value("operation") == "save") {
        SequenceProductionRecord candidate = existing ? *existing : SequenceProductionRecord{};
        const auto target = values.value("targetKey").toString().split('/');
        if (target.size() != 3) return fail(QStringLiteral("请选择场次或镜头。"));
        if (existing && targetKey(*existing) != values.value("targetKey")) return fail(QStringLiteral("已有记录不能改绑其他场次或镜头，请新建记录。"));
        const auto origin = sequenceProductionTarget(draft, target[0], target[1], target[2]);
        if (!existing && (origin.isEmpty() || target[0] != sequence.episodeId || origin.value("episodeId") != sequence.episodeId)) return fail(QStringLiteral("请选择本分集当前存在的场次或镜头。"));
        if (!existing) {
            candidate.id = QUuid::createUuidV5(QUuid(sequence.revisionId), values.value("targetKey").toString().toUtf8()).toString(QUuid::WithoutBraces);
            candidate.episodeId = target[0]; candidate.targetKind = target[1]; candidate.targetId = target[2];
        }
        candidate.status = values.value("status").toString(); candidate.note = values.value("note").toString();
        if (origin.isEmpty() && candidate.status == "complete") return fail(QStringLiteral("原场次或镜头已缺失，不能重新确认完成。"));
        if (!origin.isEmpty()) {
            candidate.episodeId = origin.value("episodeId").toString();
            candidate.targetName = origin.value("name").toString();
            candidate.basisDigest = sequenceProductionBasis(draft, sequence, target[0], target[1], target[2]);
        }
        candidate.replacements.clear(); const auto materials = sequenceProductionMaterials(draft);
        for (const auto& key : values.value("replacementKeys").toList()) {
            if (key.metaType().id() != QMetaType::QString) return fail(QStringLiteral("替代素材身份必须为文本。"));
            QVariantMap selected;
            for (const auto& value : materials) if (value.toMap().value("key") == key) { selected = value.toMap(); break; }
            if (!selected.isEmpty()) candidate.replacements.append({selected.value("kind").toString(), selected.value("assetId").toString(),
                selected.value("referenceId").toString(), selected.value("name").toString(), selected.value("sha256").toString()});
            else {
                const SequenceReplacementMaterial* retained = nullptr;
                if (existing) for (const auto& material : existing->replacements) if (sequenceProductionMaterialKey(material) == key) retained = &material;
                if (!retained) return fail(QStringLiteral("所选替代素材已缺失，请重新读取。"));
                candidate.replacements.append(*retained); warnings.append(QStringLiteral("保留原先已缺失的替代素材记录；可取消勾选移除。"));
            }
        }
        if (existing) for (auto& record : result.productionRecords) { if (record.id == recordId) record = candidate; }
        if (!existing) result.productionRecords.append(candidate);
        warnings.append(QStringLiteral("仅更新当前剪辑版本；场次与镜头状态独立，不自动汇总为完成。替代素材只作备选登记，不执行时间线替换。"));
        warnings.append(QStringLiteral("完成为人工确认；剪辑内容或该来源变化后将提示复核，替代素材未验证文件可用性。"));
    } else return fail(QStringLiteral("制作状态操作无效。"));
    if (!validateEditSequence(result, error)) return false;
    *output = std::move(result); *notices = std::move(warnings); return true;
}
} // 命名空间 sceneforge::project
