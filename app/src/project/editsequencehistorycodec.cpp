#include "editsequencehistory.h"
#include "editsequencecodec.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <stdexcept>

namespace sceneforge::project {
namespace {
constexpr qsizetype maximumBytes = 64LL * 1024 * 1024;
void check(bool ok) { if (!ok) throw std::runtime_error("invalid history"); }
void keys(const QJsonObject& value, std::initializer_list<const char*> names)
{
    check(value.size() == static_cast<qsizetype>(names.size()));
    for (const auto name : names) check(value.contains(QLatin1String(name)));
}
QString string(const QJsonObject& object, const char* name)
{ const auto value = object.value(QLatin1String(name)); check(value.isString()); return value.toString(); }
}
bool encodeSequenceHistory(const SequenceEditHistory& history, const EditSequenceDraft& current, QByteArray* bytes, QString* error)
{
    if (!bytes || !validateSequenceHistory(history, current, error)) return false;
    QJsonArray entries, redo;
    for (const auto& entry : history.entries) {
        QByteArray snapshot;
        if (!encodeEditSequence(entry.sequence, &snapshot, error)) return false;
        entries.append(QJsonObject{{"id", entry.id}, {"parentId", entry.parentId}, {"createdAt", entry.createdAt},
            {"summary", entry.summary}, {"sequence", QJsonDocument::fromJson(snapshot).object()}});
    }
    for (const auto& id : history.redoIds) redo.append(id);
    auto encoded = QJsonDocument(QJsonObject{{"formatVersion", 1}, {"versionId", history.versionId},
        {"currentId", history.currentId}, {"entries", entries}, {"redoIds", redo}}).toJson(QJsonDocument::Compact);
    if (encoded.size() > maximumBytes) {
        if (error) *error = QStringLiteral("该版本历史超过 64 MiB。请复制为新版本继续，已有内容与历史仍保留。");
        return false;
    }
    *bytes = std::move(encoded); return true;
}
bool decodeSequenceHistory(const QByteArray& bytes, const EditSequenceDraft& current, SequenceEditHistory* history, QString* error)
{
    try {
        check(history && !bytes.isEmpty() && bytes.size() <= maximumBytes && QString::fromUtf8(bytes).toUtf8() == bytes);
        const auto document = QJsonDocument::fromJson(bytes); check(document.isObject());
        const auto root = document.object(); keys(root, {"formatVersion", "versionId", "currentId", "entries", "redoIds"});
        check(root["formatVersion"].isDouble() && root["formatVersion"].toDouble() == 1);
        check(root["entries"].isArray() && root["entries"].toArray().size() <= 1000
            && root["redoIds"].isArray() && root["redoIds"].toArray().size() <= 1000);
        SequenceEditHistory decoded;
        decoded.versionId = string(root, "versionId"); decoded.currentId = string(root, "currentId");
        for (const auto& value : root["entries"].toArray()) {
            check(value.isObject()); const auto object = value.toObject();
            keys(object, {"id", "parentId", "createdAt", "summary", "sequence"}); check(object["sequence"].isObject());
            SequenceHistoryEntry entry{string(object, "id"), string(object, "parentId"), string(object, "createdAt"), string(object, "summary"), {}};
            if (!decodeEditSequence(QJsonDocument(object["sequence"].toObject()).toJson(QJsonDocument::Compact), &entry.sequence, error)) return false;
            decoded.entries.append(std::move(entry));
        }
        for (const auto& id : root["redoIds"].toArray()) { check(id.isString()); decoded.redoIds.append(id.toString()); }
        if (!validateSequenceHistory(decoded, current, error)) return false;
        *history = std::move(decoded); return true;
    } catch (const std::exception&) {
        if (error) *error = QStringLiteral("剪辑历史格式或字段损坏，原记录已保留。");
        return false;
    }
}
} // 命名空间 sceneforge::project
