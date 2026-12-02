#include "documentimportcontroller.h"
#include "../project/projectcontroller.h"

#include <QRegularExpression>
#include <QUuid>

namespace sceneforge::documents {
namespace {
QString newId() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
}

void DocumentImportController::updateTarget()
{
    m_target = {{"projectId", m_input.projectId}, {"projectTitle", m_input.projectTitle},
        {"projectType", m_input.projectType}, {"episodeId", m_input.episodeId},
        {"episodeTitle", m_input.episodePlan.isEmpty() ? QString() : m_input.episodePlan.first().toMap().value("title").toString()}};
}

QVariantList DocumentImportController::availableEpisodes() const
{
    return !m_input.newProject && m_project->currentProjectId() == m_input.projectId
        ? m_project->scriptImportTargets() : QVariantList{};
}

bool DocumentImportController::includeExistingEpisode(const QString& id)
{
    if (m_state != QStringLiteral("review") || m_input.episodePlan.size() >= 500) return false;
    for (const auto& value : m_input.episodePlan) if (value.toMap().value("id") == id) return false;
    for (const auto& value : availableEpisodes()) {
        if (value.toMap().value("id") != id) continue;
        m_input.episodePlan.append(value);
        m_acknowledged = false;
        m_error.clear();
        scheduleSave(); emit changed(); return true;
    }
    return false;
}

bool DocumentImportController::refreshPlannedTargets()
{
    if (m_state != QStringLiteral("review") || m_input.newProject || m_project->currentProjectId() != m_input.projectId) return false;
    auto plan = m_input.episodePlan;
    const auto available = availableEpisodes();
    for (auto& value : plan) {
        const auto item = value.toMap();
        if (item.value("new").toBool()) continue;
        bool found = false;
        for (const auto& current : available) if (current.toMap().value("id") == item.value("id")) {
            value = current; found = true; break;
        }
        if (!found) { m_error = QStringLiteral("目标集已删除，请移出计划并重新分配段落。"); emit changed(); return false; }
    }
    m_input.episodePlan = plan;
    m_acknowledged = false;
    m_error.clear(); updateTarget(); scheduleSave(); emit changed(); return true;
}

bool DocumentImportController::configureNewProject(const QString& title, const QString& type)
{
    if (m_state != QStringLiteral("review") || !m_input.newProject
        || (type != QStringLiteral("single_short") && type != QStringLiteral("series"))) return false;
    if (type == QStringLiteral("single_short") && m_input.episodePlan.size() > 1) {
        m_error = QStringLiteral("当前有多个分集，请先将内容归入同一集并移除其他计划。");
        emit changed(); return false;
    }
    m_input.projectTitle = title;
    m_input.projectType = type;
    m_acknowledged = false;
    m_error.clear();
    updateTarget(); scheduleSave(); emit changed(); return true;
}

bool DocumentImportController::addPlannedEpisode(const QString& title)
{
    if (m_state != QStringLiteral("review") || (!m_input.newProject && (m_project->currentProjectId() != m_input.projectId || m_project->currentProjectType() != QStringLiteral("series")))
        || title.trimmed().isEmpty() || m_input.episodePlan.size() >= 500) return false;
    m_input.episodePlan.append(QVariantMap{{"id", newId()}, {"title", title.trimmed()}, {"new", true}});
    m_input.projectType = QStringLiteral("series");
    m_acknowledged = false;
    m_error.clear();
    updateTarget(); scheduleSave(); emit changed(); return true;
}

bool DocumentImportController::renamePlannedEpisode(const QString& id, const QString& title)
{
    if (m_state != QStringLiteral("review") || title.trimmed().isEmpty()) return false;
    for (auto& value : m_input.episodePlan) {
        auto item = value.toMap();
        if (item.value("id").toString() != id) continue;
        if (!item.value("new").toBool()) return false;
        item.insert("title", title.trimmed());
        value = item;
        m_acknowledged = false;
        m_error.clear();
        updateTarget(); scheduleSave(); emit changed(); return true;
    }
    return false;
}

bool DocumentImportController::removePlannedEpisode(const QString& id)
{
    if (m_state != QStringLiteral("review") || m_input.episodePlan.size() < 2) return false;
    for (const auto& row : m_review.blocks()) {
        if (row.toMap().value("episodeId").toString() == id) {
            m_error = QStringLiteral("该集仍有候选段落，请先调整段落归属再移除。");
            emit changed(); return false;
        }
    }
    for (qsizetype index = 0; index < m_input.episodePlan.size(); ++index) {
        if (m_input.episodePlan[index].toMap().value("id").toString() != id) continue;
        m_input.episodePlan.removeAt(index);
        m_input.episodeId = m_input.episodePlan.first().toMap().value("id").toString();
        m_acknowledged = false;
        m_error.clear();
        updateTarget(); scheduleSave(); emit changed(); return true;
    }
    return false;
}

bool DocumentImportController::assignEpisode(int index, const QString& id, bool following)
{
    if (m_state != QStringLiteral("review")) return false;
    for (const auto& value : m_input.episodePlan) {
        if (value.toMap().value("id").toString() != id) continue;
        m_acknowledged = false;
        m_error.clear();
        return m_review.assignEpisode(index, id, following);
    }
    return false;
}

bool DocumentImportController::suggestEpisodes()
{
    if (m_state != QStringLiteral("review") || (!m_input.newProject && (m_project->currentProjectId() != m_input.projectId || m_project->currentProjectType() != QStringLiteral("series")))) return false;
    if (m_input.episodePlan.size() != 1) {
        m_error = QStringLiteral("已有多集计划，请手工调整；如需重新建议，请先合并为一集。");
        emit changed(); return false;
    }
    // 只使用独立的明确集标题作为建议，正文中的“第二集……”不作为边界。
    static const QRegularExpression heading(QStringLiteral(
        "^(?:第\\s*[0-9０-９一二三四五六七八九十百零〇两]+\\s*集|Episode\\s+[0-9]+)(?:$|[\\s:：·.\\-—]+[^\\r\\n]{0,100}$)"),
        QRegularExpression::CaseInsensitiveOption);
    auto blocks = m_review.blocks();
    QVariantList plan;
    QString current;
    int headings = 0;
    for (auto& value : blocks) {
        auto row = value.toMap();
        const auto title = row.value("text").toString().trimmed();
        if (row.value("included").toBool() && heading.match(title).hasMatch()) {
            current = newId();
            plan.append(QVariantMap{{"id", current}, {"title", title}, {"new", true}});
            ++headings;
        } else if (current.isEmpty()) {
            current = newId();
            plan.append(QVariantMap{{"id", current}, {"title", QStringLiteral("前置内容（待整理）")}, {"new", true}});
        }
        row.insert("episodeId", current);
        row.insert("reviewed", false);
        value = row;
    }
    if (headings == 0 || plan.size() > 500) {
        m_error = QStringLiteral("没有找到明确的独立集标题，或建议超过 500 集；请手工添加并分配剧集。");
        emit changed(); return false;
    }
    m_input.episodePlan = plan;
    m_input.episodeId = plan.first().toMap().value("id").toString();
    if (plan.size() > 1) m_input.projectType = QStringLiteral("series");
    m_review.setBlocks(blocks);
    m_acknowledged = false;
    m_error.clear();
    updateTarget(); scheduleSave(); emit changed(); return true;
}

} // 命名空间 sceneforge::documents
