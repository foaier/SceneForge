#include "aibiblecandidateapplier.h"

#include "biblecatalog.h"

#include <QJsonObject>
#include <QSet>
#include <QUuid>

#include <algorithm>

namespace sceneforge::project {

bool AiBibleCandidateApplier::apply(ProjectDraft& draft,
                                    const QString& targetType,
                                    const QString& targetId,
                                    const QJsonArray& candidates,
                                    QString* errorMessage)
{
    const auto fail = [errorMessage](const QString& message) {
        if (errorMessage != nullptr) {
            *errorMessage = message;
        }
        return false;
    };
    if (candidates.isEmpty() || candidates.size() > 50) {
        return fail(QStringLiteral("请至少选择一项，且一次最多采纳 50 条创作圣经候选。"));
    }

    EpisodeDraft* targetEpisode = nullptr;
    if (targetType == QStringLiteral("episode")) {
        const auto episode = std::find_if(draft.episodes.begin(), draft.episodes.end(),
                                          [&targetId](const EpisodeDraft& item) {
                                              return item.id == targetId;
                                          });
        if (episode == draft.episodes.end()) {
            return fail(QStringLiteral("候选所关联的剧集已不存在，正式设定未改变。"));
        }
        targetEpisode = &*episode;
    } else if (targetType != QStringLiteral("project")) {
        return fail(QStringLiteral("创作圣经候选的目标类型无效。"));
    }

    QList<BibleItemDraft> selectedItems;
    QSet<QString> selectedNames;
    for (const QJsonValue& value : candidates) {
        if (!value.isObject()) {
            return fail(QStringLiteral("创作圣经候选必须是对象列表，正式设定未改变。"));
        }
        const QJsonObject object = value.toObject();
        if (!object.value(QStringLiteral("selected")).toBool(false)) {
            continue;
        }

        BibleItemDraft item;
        item.itemType = object.value(QStringLiteral("type")).toString();
        item.name = object.value(QStringLiteral("name")).toString().trimmed();
        item.description = object.value(QStringLiteral("description")).toString().trimmed();
        item.certaintyStatus = object.value(QStringLiteral("certaintyStatus")).toString(
            QStringLiteral("provisional"));
        if (!biblecatalog::isItemType(item.itemType) || item.name.isEmpty()
            || (item.certaintyStatus != QStringLiteral("provisional")
                && item.certaintyStatus != QStringLiteral("undecided"))) {
            return fail(QStringLiteral("候选类型、名称或确定性状态无效；正式设定未改变。"));
        }
        const QString normalizedName = item.itemType + QLatin1Char('\n')
                                       + item.name.toCaseFolded();
        if (selectedNames.contains(normalizedName)) {
            return fail(QStringLiteral("所选候选中存在同类型同名条目，请先编辑或取消其中一项。"));
        }
        selectedNames.insert(normalizedName);
        const auto duplicate = std::find_if(
            draft.bibleItems.cbegin(), draft.bibleItems.cend(),
            [&item](const BibleItemDraft& current) {
                return current.itemType == item.itemType
                       && current.name.compare(item.name, Qt::CaseInsensitive) == 0;
            });
        if (duplicate != draft.bibleItems.cend()) {
            return fail(QStringLiteral("作品中已有同类型同名设定；请调整名称或取消该候选。"));
        }

        const QJsonValue detailsValue = object.value(QStringLiteral("details"));
        if (!detailsValue.isUndefined() && !detailsValue.isObject()) {
            return fail(QStringLiteral("候选设定详情必须是字段对象，正式设定未改变。"));
        }
        const QJsonObject details = detailsValue.toObject();
        for (auto detail = details.begin(); detail != details.end(); ++detail) {
            if (!biblecatalog::isDetailField(item.itemType, detail.key())
                || !detail.value().isString()) {
                return fail(QStringLiteral("候选包含与设定类型不匹配的详情字段，正式设定未改变。"));
            }
            const QString text = detail.value().toString().trimmed();
            if (!text.isEmpty()) {
                item.details.insert(detail.key(), text);
            }
        }
        selectedItems.append(item);
    }
    if (selectedItems.isEmpty()) {
        return fail(QStringLiteral("至少选择一项创作圣经候选后才能采纳。"));
    }

    // AI 提议只按暂定或待决定状态写入，且只添加用户勾选的设定。
    for (BibleItemDraft& item : selectedItems) {
        item.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        item.contentStatus = QStringLiteral("draft");
        draft.bibleItems.append(item);
        if (targetEpisode != nullptr) {
            targetEpisode->bibleItemIds.append(item.id);
        }
    }
    if (errorMessage != nullptr) {
        errorMessage->clear();
    }
    return true;
}

} // namespace sceneforge::project
