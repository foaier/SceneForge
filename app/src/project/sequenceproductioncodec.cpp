#include "sequenceproductioncodec.h"
#include <QJsonObject>
#include <stdexcept>

namespace sceneforge::project {
namespace {
void check(bool condition)
{ if (!condition) throw std::invalid_argument("制作状态字段或类型损坏。"); }
QString string(const QJsonObject& value, const char* key)
{ check(value[key].isString()); return value[key].toString(); }
QJsonObject object(const QJsonValue& value, QStringList keys)
{
    check(value.isObject()); const auto result = value.toObject(); keys.sort(); check(result.keys() == keys); return result;
}
}
QJsonArray sequenceProductionJson(const QList<SequenceProductionRecord>& records)
{
    QJsonArray values;
    for (const auto& record : records) {
        QJsonArray materials;
        for (const auto& material : record.replacements) materials.append(QJsonObject{
            {"kind", material.kind}, {"assetId", material.assetId}, {"referenceId", material.referenceId},
            {"name", material.name}, {"sha256", material.sha256}});
        values.append(QJsonObject{{"id", record.id}, {"episodeId", record.episodeId}, {"targetKind", record.targetKind},
            {"targetId", record.targetId}, {"targetName", record.targetName}, {"status", record.status}, {"note", record.note},
            {"basisDigest", record.basisDigest}, {"replacements", materials}});
    }
    return values;
}
QList<SequenceProductionRecord> readSequenceProduction(const QJsonArray& values)
{
    check(values.size() <= 10000); QList<SequenceProductionRecord> records; qsizetype count = 0;
    for (const auto& value : values) {
        const auto row = object(value, {"id", "episodeId", "targetKind", "targetId", "targetName", "status", "note", "basisDigest", "replacements"});
        SequenceProductionRecord record{string(row, "id"), string(row, "episodeId"), string(row, "targetKind"),
            string(row, "targetId"), string(row, "targetName"), string(row, "status"), string(row, "note"), string(row, "basisDigest"), {}};
        check(row["replacements"].isArray());
        for (const auto& entry : row["replacements"].toArray()) {
            check(++count <= 20000);
            const auto material = object(entry, {"kind", "assetId", "referenceId", "name", "sha256"});
            record.replacements.append({string(material, "kind"), string(material, "assetId"), string(material, "referenceId"),
                string(material, "name"), string(material, "sha256")});
        }
        records.append(std::move(record));
    }
    return records;
}
} // 命名空间 sceneforge::project
