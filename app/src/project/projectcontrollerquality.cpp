#include "projectcontroller.h"

#include "qualityanalyzer.h"
#include "storyboardanalyzer.h"
#include <QDir>
#include <QFileInfo>
#include <QJsonObject>
#include <algorithm>

namespace sceneforge::project {
namespace {

ProjectDraft draftWithAvailableMediaFiles(const ProjectDraft& source, const QString& projectPath)
{
    ProjectDraft checked = source;
    checked.mediaAssets.erase(std::remove_if(checked.mediaAssets.begin(), checked.mediaAssets.end(),
        [&projectPath](const MediaAssetDraft& asset) {
            const QFileInfo fileInfo(QDir(projectPath).filePath(asset.relativePath));
            return !fileInfo.isFile() || fileInfo.size() != asset.fileSize;
        }), checked.mediaAssets.end());
    return checked;
}

} // namespace

void ProjectController::runQualityCheck()
{
    if (!hasOpenProject()) {
        setError(QStringLiteral("请先打开作品，再检查剧本。"));
        return;
    }
    QString error;
    const QVariantMap statuses = m_repository.loadQualityFindingReviews(&error);
    if (!error.isEmpty()) {
        m_qualityReport.clear();
        emit qualityReportChanged();
        setError(error);
        return;
    }
    const ProjectDraft checkedDraft = draftWithAvailableMediaFiles(m_draft, currentProjectPath());
    m_qualityReport = QualityAnalyzer::analyze(checkedDraft, statuses);
    m_qualityReport.insert(QStringLiteral("kind"), QStringLiteral("combined"));
    m_qualityReport.insert(QStringLiteral("projectId"), currentProjectId());
    clearError();
    emit qualityReportChanged();
}

bool ProjectController::setQualityFindingStatus(const QString& findingId,
                                                const QString& status)
{
    const auto findings = m_qualityReport.value(QStringLiteral("findings")).toList();
    if (std::none_of(findings.cbegin(), findings.cend(), [&](const QVariant& value) {
            return value.toMap().value(QStringLiteral("id")).toString() == findingId;
        })) {
        setError(QStringLiteral("检查依据已变化，请重新检查后再处理提示。"));
        return false;
    }
    const QString storedStatus = status == QStringLiteral("open") ? QString() : status;
    QString error;
    if (!m_repository.setQualityFindingStatus(findingId, storedStatus, &error)) {
        setError(error);
        return false;
    }
    return refreshQualityCheck();
}

bool ProjectController::setQualityFindingIntentional(const QString& projectId,
                                                     const QVariantMap& baseline,
                                                     const QString& reason)
{
    const auto findings = m_qualityReport.value(QStringLiteral("findings")).toList();
    const auto id = baseline.value(QStringLiteral("id")).toString();
    const auto current = std::find_if(findings.cbegin(), findings.cend(), [&](const QVariant& value) {
        return value.toMap().value(QStringLiteral("id")).toString() == id;
    });
    // 窗口只持有预览快照，确认前复核作品、依据和原处理状态，防止迟到覆盖。
    if (!hasOpenProject() || projectId != currentProjectId() || current == findings.cend()
        || current->toMap().value(QStringLiteral("category")) != QStringLiteral("storyboard")
        || QJsonObject::fromVariantMap(current->toMap()) != QJsonObject::fromVariantMap(baseline)) {
        setError(QStringLiteral("作品、检查依据或处理状态已变化，请重新检查并打开提示。"));
        return false;
    }
    QString error;
    if (!m_repository.setQualityFindingStatus(id, QStringLiteral("intentional"), &error, reason)) {
        setError(error);
        return false;
    }
    return refreshQualityCheck();
}

bool ProjectController::refreshQualityCheck()
{
    // 处理提示后重新检查同一范围，不根据当前选中的剧集扩大或更换目标。
    if (m_qualityReport.value(QStringLiteral("kind")) == QStringLiteral("storyboard")) {
        const auto scope = m_qualityReport.value(QStringLiteral("scope")).toMap();
        return runStoryboardCheck(currentProjectId(), scope.value(QStringLiteral("type")).toString(),
                                  scope.value(QStringLiteral("targetId")).toString());
    }
    runQualityCheck();
    return errorMessage().isEmpty();
}

bool ProjectController::runStoryboardCheck(const QString& projectId, const QString& scopeType,
                                            const QString& targetId)
{
    const auto reject = [this](const QString& message) {
        m_qualityReport.clear();
        emit qualityReportChanged();
        setError(message);
        return false;
    };
    if (!hasOpenProject() || currentProjectId() != projectId) {
        return reject(QStringLiteral("作品已关闭或切换，请重新选择检查范围。"));
    }
    QString error;
    const auto statuses = m_repository.loadQualityFindingReviews(&error);
    if (!error.isEmpty()) return reject(error);
    const ProjectDraft checkedDraft = draftWithAvailableMediaFiles(m_draft, currentProjectPath());
    const auto storyboard = StoryboardAnalyzer::analyze(checkedDraft, statuses, scopeType, targetId);
    if (!storyboard.value(QStringLiteral("valid")).toBool()) {
        return reject(storyboard.value(QStringLiteral("error")).toString());
    }
    auto findings = storyboard.value(QStringLiteral("findings")).toList();
    std::stable_sort(findings.begin(), findings.end(), [](const QVariant& a, const QVariant& b) {
        const auto left = a.toMap();
        const auto right = b.toMap();
        const bool leftOpen = left.value(QStringLiteral("status")).toString().isEmpty();
        const bool rightOpen = right.value(QStringLiteral("status")).toString().isEmpty();
        if (leftOpen != rightOpen) return leftOpen;
        return left.value(QStringLiteral("location")).toString() < right.value(QStringLiteral("location")).toString();
    });
    m_qualityReport = {{"kind", QStringLiteral("storyboard")}, {"projectId", projectId},
        {"scope", storyboard.value(QStringLiteral("scope"))}, {"storyboard", storyboard},
        {"findings", findings}, {"findingCount", findings.size()}, {"openFindingCount", std::count_if(
            findings.cbegin(), findings.cend(), [](const QVariant& value) {
                return value.toMap().value(QStringLiteral("status")).toString().isEmpty();
            })}};
    clearError();
    emit qualityReportChanged();
    return true;
}

} // 命名空间 sceneforge::project
