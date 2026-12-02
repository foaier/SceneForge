#include "importreviewmodel.h"
#include "importstructuresuggestions.h"
#include "../project/scriptcatalog.h"
#include <QJsonObject>
#include <QSet>
#include <cmath>

namespace sceneforge::documents {

int ImportReviewModel::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : static_cast<int>(m_blocks.size()); }
QHash<int, QByteArray> ImportReviewModel::roleNames() const { return {{Qt::UserRole, "blockData"}}; }
QVariant ImportReviewModel::data(const QModelIndex& index, int role) const
{
    return index.isValid() && index.row() >= 0 && index.row() < rowCount() && role == Qt::UserRole
        ? m_blocks[index.row()] : QVariant();
}
QVariantMap ImportReviewModel::block(int index) const
{
    return index >= 0 && index < rowCount() ? m_blocks[index].toMap() : QVariantMap();
}
void ImportReviewModel::setBlocks(const QVariantList& blocks)
{
    beginResetModel();
    m_blocks = blocks;
    ++m_revision;
    endResetModel();
    emit reviewChanged();
}
void ImportReviewModel::changed(int row)
{
    ++m_revision;
    emit dataChanged(index(row), index(row), {Qt::UserRole});
    emit reviewChanged();
}
bool ImportReviewModel::edit(int index, const QString& type, const QString& text, bool included)
{
    if (index < 0 || index >= rowCount() || text.size() > 1000000
        || !project::scriptcatalog::isBlockType(type)) return false;
    auto row = block(index);
    if (row.value("type").toString() == type && row.value("text").toString() == text
        && row.value("included").toBool() == included) return true;
    row.insert("type", type);
    row.insert("text", text);
    row.insert("included", included);
    row.insert("reviewed", false);
    m_blocks[index] = row;
    changed(index);
    return true;
}
void ImportReviewModel::review(int index, bool reviewed)
{
    if (index < 0 || index >= rowCount()) return;
    auto row = block(index);
    row.insert("reviewed", reviewed);
    m_blocks[index] = row;
    changed(index);
}
void ImportReviewModel::reviewAll()
{
    ++m_revision;
    for (auto& value : m_blocks) {
        auto row = value.toMap();
        row.insert("reviewed", true);
        value = row;
    }
    if (!m_blocks.isEmpty()) emit dataChanged(index(0), index(rowCount() - 1), {Qt::UserRole});
    emit reviewChanged();
}
bool ImportReviewModel::ready() const
{
    bool included = false;
    for (const auto& value : m_blocks) {
        const auto row = value.toMap();
        if (!row.value("reviewed").toBool()) return false;
        included = included || row.value("included").toBool();
    }
    return included;
}
bool ImportReviewModel::split(int index, int cursor)
{
    if (index < 0 || index >= rowCount() || rowCount() >= 5000) return false;
    auto first = block(index);
    const auto text = first.value("text").toString();
    if (cursor <= 0 || cursor >= text.size()
        || (text[cursor - 1].isHighSurrogate() && text[cursor].isLowSurrogate())) return false;
    auto second = first;
    first.insert("text", text.left(cursor));
    second.insert("text", text.mid(cursor));
    second.insert("type", "unstructured_text");
    first.insert("reviewed", false);
    second.insert("reviewed", false);
    // 两段都保留原始来源，拆分只改变候选正文。
    m_blocks[index] = first;
    beginInsertRows({}, index + 1, index + 1);
    m_blocks.insert(index + 1, second);
    endInsertRows();
    changed(index);
    return true;
}
bool ImportReviewModel::mergeNext(int index)
{
    if (index < 0 || index + 1 >= rowCount()) return false;
    auto first = block(index);
    const auto next = block(index + 1);
    if (first.value("episodeId") != next.value("episodeId")) return false;
    if (!first.value("included").toBool() || !next.value("included").toBool()) return false;
    const auto text = first.value("text").toString() + QLatin1Char('\n') + next.value("text").toString();
    if (text.size() > 1000000) return false;
    first.insert("text", text);
    first.insert("original", first.value("original").toString() + QLatin1Char('\n') + next.value("original").toString());
    first.insert("location", first.value("location").toString() + QStringLiteral("；") + next.value("location").toString());
    auto runs = first.value("runs").toList();
    runs.append(next.value("runs").toList());
    first.insert("runs", runs);
    // 合并只整理候选正文，两段的转换损失仍须保留；拆分后再合并不重复堆积相同提示。
    auto notices = first.value("notice").toString().split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const auto& notice : next.value("notice").toString().split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        if (!notices.contains(notice)) notices.append(notice);
    }
    first.insert("notice", notices.join(QLatin1Char('\n')));
    first.insert("special", first.value("special").toBool() || next.value("special").toBool());
    first.insert("reviewed", false);
    m_blocks[index] = first;
    beginRemoveRows({}, index + 1, index + 1);
    m_blocks.removeAt(index + 1);
    endRemoveRows();
    changed(index);
    return true;
}

bool ImportReviewModel::assignEpisode(int index, const QString& episodeId, bool following)
{
    if (index < 0 || index >= rowCount() || episodeId.isEmpty()) return false;
    ++m_revision;
    const int end = following ? rowCount() : index + 1;
    for (int rowIndex = index; rowIndex < end; ++rowIndex) {
        auto row = block(rowIndex);
        row.insert("episodeId", episodeId);
        row.insert("reviewed", false);
        m_blocks[rowIndex] = row;
    }
    emit dataChanged(this->index(index), this->index(end - 1), {Qt::UserRole});
    emit reviewChanged();
    return true;
}

QVariantMap ImportReviewModel::structureSuggestions() const
{
    return {{"revision", QString::number(m_revision)}, {"suggestions", suggestImportStructure(m_blocks)}};
}

bool ImportReviewModel::applyStructureSuggestions(const QVariantMap& preview, const QVariantList& rows)
{
    if (rows.isEmpty() || QJsonObject::fromVariantMap(preview) != QJsonObject::fromVariantMap(structureSuggestions())) return false;
    QSet<int> selected;
    for (const auto& value : rows) {
        bool ok = false;
        const auto number = value.toDouble(&ok);
        if (!ok || !std::isfinite(number) || number < 0 || number >= rowCount()
            || std::floor(number) != number || selected.contains(static_cast<int>(number))) return false;
        selected.insert(static_cast<int>(number));
    }
    QMap<int, QVariantMap> suggestions;
    for (const auto& value : preview.value("suggestions").toList()) {
        const auto suggestion = value.toMap();
        suggestions.insert(suggestion.value("row").toInt(), suggestion);
    }
    for (const auto row : selected) if (!suggestions.contains(row)) return false;
    QVariantList result;
    for (int i = 0; i < rowCount(); ++i) {
        const auto source = block(i);
        if (!selected.contains(i)) { result.append(source); continue; }
        const auto suggestion = suggestions.value(i);
        for (const auto& partValue : suggestion.value("parts").toList()) {
            auto row = source;
            const auto part = partValue.toMap();
            row.insert("type", part.value("type"));
            row.insert("text", part.value("text"));
            row.insert("reviewed", false);
            const auto notice = source.value("notice").toString();
            row.insert("notice", (notice.isEmpty() ? QString() : notice + '\n') + suggestion.value("reason").toString());
            result.append(row);
        }
    }
    if (result.size() > 5000) return false;
    // 全部校验后才替换校正副本；正式作品仍只由导入总确认入口写入。
    setBlocks(result);
    return true;
}

} // 命名空间 sceneforge::documents
