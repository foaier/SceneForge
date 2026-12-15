#include "aibibleupdatecandidateapplier.h"

#include "biblecatalog.h"

#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

#include <algorithm>

namespace sceneforge::project {
namespace {

QJsonObject editableSnapshot(const BibleItemDraft& item)
{
    return {
        {QStringLiteral("id"), item.id},
        {QStringLiteral("type"), item.itemType},
        {QStringLiteral("name"), item.name},
        {QStringLiteral("description"), item.description},
        {QStringLiteral("contentStatus"), item.contentStatus},
        {QStringLiteral("certaintyStatus"), item.certaintyStatus},
        {QStringLiteral("details"), QJsonObject::fromVariantMap(item.details)}
    };
}

} // namespace

QString AiBibleUpdateCandidateApplier::fingerprint(const BibleItemDraft& item)
{
    return QString::fromLatin1(QCryptographicHash::hash(
        QJsonDocument(editableSnapshot(item)).toJson(QJsonDocument::Compact),
        QCryptographicHash::Sha256).toHex());
}

bool AiBibleUpdateCandidateApplier::apply(ProjectDraft& draft,
                                          const QString& targetItemId,
                                          const QString& expectedFingerprint,
                                          const QJsonArray& candidates,
                                          QString* errorMessage)
{
    const auto fail = [errorMessage](const QString& message) {
        if (errorMessage != nullptr) {
            *errorMessage = message;
        }
        return false;
    };
    if (targetItemId.isEmpty() || expectedFingerprint.isEmpty()
        || candidates.isEmpty() || candidates.size() > 10) {
        return fail(QStringLiteral("创作圣经修改候选的目标、版本或数量无效。"));
    }
    auto target = std::find_if(draft.bibleItems.begin(), draft.bibleItems.end(),
                               [&targetItemId](const BibleItemDraft& item) {
                                   return item.id == targetItemId;
                               });
    if (target == draft.bibleItems.end()) {
        return fail(QStringLiteral("创作圣经目标已删除，正式设定未改变。"));
    }
    if (fingerprint(*target) != expectedFingerprint) {
        return fail(QStringLiteral("生成期间创作圣经条目已变化；请重新生成候选。"));
    }
    if (target->certaintyStatus == QStringLiteral("immutable")) {
        return fail(QStringLiteral("此条目标记为禁止改变，不能应用 AI 修改候选。"));
    }

    BibleItemDraft proposed = *target;
    bool selected = false;
    QSet<QString> appliedFields;
    for (const QJsonValue& value : candidates) {
        if (!value.isObject()) {
            return fail(QStringLiteral("创作圣经修改候选必须是对象列表。"));
        }
        const QJsonObject candidate = value.toObject();
        if (!candidate.value(QStringLiteral("selected")).toBool(false)) {
            continue;
        }
        selected = true;
        if (candidate.value(QStringLiteral("targetId")).toString() != targetItemId) {
            return fail(QStringLiteral("候选指向了其他设定，正式创作圣经未改变。"));
        }
        const QString candidateType = candidate.value(QStringLiteral("type")).toString();
        if (!candidateType.isEmpty() && candidateType != target->itemType) {
            return fail(QStringLiteral("AI 修改候选不得更改设定类型。"));
        }
        const QJsonValue nameValue = candidate.value(QStringLiteral("name"));
        const QJsonValue descriptionValue = candidate.value(QStringLiteral("description"));
        const QJsonValue detailsValue = candidate.value(QStringLiteral("details"));
        const QJsonValue selectedFieldsValue = candidate.value(QStringLiteral("selectedFields"));
        if ((!nameValue.isUndefined() && !nameValue.isString())
            || (!descriptionValue.isUndefined() && !descriptionValue.isString())
            || (!detailsValue.isUndefined() && !detailsValue.isObject())
            || (!selectedFieldsValue.isUndefined() && !selectedFieldsValue.isArray())) {
            return fail(QStringLiteral("候选名称、说明或详情字段格式无效。"));
        }
        const QJsonObject details = detailsValue.toObject();
        QSet<QString> selectedFields;
        if (selectedFieldsValue.isArray()) {
            for (const QJsonValue& selectedField : selectedFieldsValue.toArray()) {
                if (!selectedField.isString()) {
                    return fail(QStringLiteral("候选字段选择格式无效。"));
                }
                selectedFields.insert(selectedField.toString());
            }
        } else {
            if (nameValue.isString()) {
                selectedFields.insert(QStringLiteral("name"));
            }
            if (descriptionValue.isString()) {
                selectedFields.insert(QStringLiteral("description"));
            }
            for (auto field = details.begin(); field != details.end(); ++field) {
                selectedFields.insert(QStringLiteral("details.") + field.key());
            }
        }
        if (selectedFields.contains(QStringLiteral("name"))) {
            if (!nameValue.isString()) {
                return fail(QStringLiteral("候选选择了不存在的名称字段。"));
            }
            proposed.name = nameValue.toString().trimmed();
        }
        if (selectedFields.contains(QStringLiteral("description"))) {
            if (!descriptionValue.isString()) {
                return fail(QStringLiteral("候选选择了不存在的说明字段。"));
            }
            proposed.description = descriptionValue.toString();
        }
        for (const QString& selectedField : selectedFields) {
            if (selectedField.startsWith(QStringLiteral("details."))) {
                const QString key = selectedField.mid(8);
                if (key.isEmpty() || !details.contains(key)) {
                    return fail(QStringLiteral("候选选择了不存在的详情字段。"));
                }
            } else if (selectedField != QStringLiteral("name")
                       && selectedField != QStringLiteral("description")) {
                return fail(QStringLiteral("候选包含不支持的修改字段。"));
            }
        }
        for (auto field = details.begin(); field != details.end(); ++field) {
            if (!selectedFields.contains(QStringLiteral("details.") + field.key())) {
                continue;
            }
            if (!biblecatalog::isDetailField(target->itemType, field.key())
                || !field.value().isString()) {
                return fail(QStringLiteral("候选详情字段与设定类型不匹配。"));
            }
            proposed.details.insert(field.key(), field.value().toString());
        }
        if (selectedFields.isEmpty()) {
            return fail(QStringLiteral("所选修改候选没有勾选任何字段。"));
        }
        for (const QString& field : selectedFields) {
            if (appliedFields.contains(field)) {
                return fail(QStringLiteral("多个候选同时修改了同一字段，请只选择一项建议。"));
            }
            appliedFields.insert(field);
        }
    }
    if (!selected) {
        return fail(QStringLiteral("至少选择一项修改建议后才能采纳。"));
    }
    if (proposed.name.trimmed().isEmpty()) {
        return fail(QStringLiteral("创作圣经条目名称不能为空。"));
    }
    const auto duplicate = std::find_if(
        draft.bibleItems.cbegin(), draft.bibleItems.cend(),
        [&targetItemId, &proposed](const BibleItemDraft& item) {
            return item.id != targetItemId
                   && biblecatalog::identityKey(item.itemType, item.name, item.details)
                       == biblecatalog::identityKey(proposed.itemType, proposed.name, proposed.details);
        });
    if (duplicate != draft.bibleItems.cend()) {
        return fail(QStringLiteral("同类型且语言方向相同的创作圣经条目已存在，请先修改词条。"));
    }
    if (fingerprint(proposed) == expectedFingerprint) {
        return fail(QStringLiteral("所选候选没有提出实际修改。"));
    }

    // 候选只修改可编辑字段，原有身份、确定性状态和来源关系保持不变。
    target->name = proposed.name;
    target->description = proposed.description;
    target->details = proposed.details;
    if (errorMessage != nullptr) {
        errorMessage->clear();
    }
    return true;
}

} // namespace sceneforge::project
