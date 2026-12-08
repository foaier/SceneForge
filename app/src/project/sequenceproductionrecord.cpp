#include "sequenceproductionrecord.h"
#include <QUuid>
#include <algorithm>

namespace sceneforge::project {
namespace {
bool identity(const QString& value)
{ const QUuid id(value); return !id.isNull() && id.toString(QUuid::WithoutBraces) == value; }
bool digest(const QString& value)
{
    return value.size() == 64 && std::all_of(value.cbegin(), value.cend(), [](QChar c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    });
}
bool text(const QString& value, qsizetype maximum, bool required = false)
{ return value.size() <= maximum && !value.contains(QChar::Null) && (!required || !value.trimmed().isEmpty()); }
}
QString sequenceProductionStatusName(const QString& status)
{
    if (status == "not_started") return QStringLiteral("未开始");
    if (status == "in_progress") return QStringLiteral("剪辑中");
    if (status == "needs_shot") return QStringLiteral("待补镜头");
    if (status == "complete") return QStringLiteral("剪辑完成（用户标记）");
    return QStringLiteral("未标记");
}
bool validateSequenceProductionRecords(const QList<SequenceProductionRecord>& records,
    QSet<QString>* identities, QString* error)
{
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    if (!identities || records.size() > 10000) return fail(QStringLiteral("制作状态数量超过 10000 或校验上下文无效。"));
    QSet<QString> targets; qsizetype replacements = 0;
    for (const auto& record : records) {
        const auto key = record.targetKind + '/' + record.targetId;
        if (!identity(record.id) || identities->contains(record.id) || !identity(record.episodeId)
            || !identity(record.targetId) || (record.targetKind != "scene" && record.targetKind != "shot")
            || targets.contains(key) || !text(record.targetName, 1000, true) || !text(record.note, 10000)
            || !QStringList{"not_started", "in_progress", "needs_shot", "complete"}.contains(record.status)
            || !digest(record.basisDigest))
            return fail(QStringLiteral("制作状态的身份、来源、进度或说明无效；同一场次或镜头只能保存一条状态。"));
        identities->insert(record.id); targets.insert(key);
        QSet<QString> selected;
        for (const auto& material : record.replacements) {
            const auto materialKey = material.kind + '/' + material.referenceId + '/' + material.assetId;
            if (++replacements > 20000 || !identity(material.assetId) || !text(material.name, 1000, true)
                || !digest(material.sha256) || selected.contains(materialKey)
                || (material.kind != "media" && material.kind != "visual")
                || (material.kind == "visual" ? !identity(material.referenceId) : !material.referenceId.isEmpty()))
                return fail(QStringLiteral("替代素材身份、摘要或名称无效、重复，或引用总数超过 20000。"));
            selected.insert(materialKey);
        }
    }
    return true;
}
} // 命名空间 sceneforge::project
