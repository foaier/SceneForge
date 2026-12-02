#include "projectcontroller.h"
#include "scriptimportapplier.h"
#include "projectimportcreator.h"
#include "../documents/importsourcearchive.h"

#include <QJsonDocument>
#include <QJsonObject>

namespace sceneforge::project {

QVariantList ProjectController::scriptImportTargets() const
{
    QVariantList result;
    for (const auto& episode : m_draft.episodes)
        result.append(QVariantMap{{"id", episode.id}, {"title", episode.title}, {"new", false},
            {"fingerprint", importTargetFingerprint(episode)}});
    return result;
}

QVariantMap ProjectController::scriptImportTarget() const
{
    const auto* episode = selectedEpisode();
    if (!episode || !hasOpenProject()) return {};
    return {{QStringLiteral("projectId"), currentProjectId()}, {QStringLiteral("episodeId"), episode->id},
        {QStringLiteral("projectTitle"), currentProjectName()}, {QStringLiteral("episodeTitle"), episode->title},
        {QStringLiteral("fingerprint"), importTargetFingerprint(*episode)}};
}

QVariantList ProjectController::documentImports() const
{
    QVariantList results;
    for (const auto& record : m_draft.documentImports) {
        results.append(QVariantMap{{QStringLiteral("id"), record.id}, {QStringLiteral("sourceName"), record.sourceName},
            {QStringLiteral("createdAt"), record.createdAt}, {QStringLiteral("relativePath"), record.relativePath},
            {QStringLiteral("report"), QJsonDocument::fromJson(record.reportJson.toUtf8()).object().toVariantMap()}});
    }
    return results;
}

QUrl ProjectController::importedSourceUrl(const QString& importId)
{
    for (const auto& record : m_draft.documentImports) {
        if (record.id != importId) continue;
        const auto path = documents::verifiedImportSource(currentProjectPath(), record);
        if (!path.isEmpty()) {
            clearError();
            return QUrl::fromLocalFile(path);
        }
        setError(QStringLiteral("导入原件缺失、未随资料包恢复或摘要不一致，已阻止打开。缺失文件可通过“重新提供原件”补回。"));
        return {};
    }
    setError(QStringLiteral("没有找到该导入记录。"));
    return {};
}

bool ProjectController::restoreImportedSource(const QString& projectId, const QString& importId,
                                               const QUrl& source)
{
    if (!hasOpenProject() || projectId != currentProjectId()) {
        setError(QStringLiteral("作品已关闭或切换，请在目标作品的导入记录中重新选择原件。"));
        return false;
    }
    if (!source.isLocalFile() || source.toLocalFile().isEmpty()) {
        setError(QStringLiteral("请选择本机原件文件。"));
        return false;
    }
    for (const auto& record : m_draft.documentImports) {
        if (record.id != importId) continue;
        QString error;
        if (!documents::restoreImportSource(currentProjectPath(), record, source.toLocalFile(), &error)) {
            setError(error);
            return false;
        }
        cancelProjectPackagePreview();
        clearError();
        setOperationMessage(QStringLiteral("已核验并补回原件：%1。剧本、版本和校正记录保持不变。")
                                .arg(record.sourceName));
        return true;
    }
    setError(QStringLiteral("没有找到该导入记录，未写入原件。"));
    return false;
}

bool ProjectController::commitScriptImport(const documents::ScriptImport& input, QString* error)
{
    if (input.newProject) {
        if (hasOpenProject()) {
            *error = QStringLiteral("请先关闭当前作品，再确认从文档新建作品。");
            return false;
        }
        QString path;
        if (!createImportedProject(libraryRoot(), input, &path, error)) return false;
        refreshProjects();
        if (!openProject(path)) { *error = errorMessage(); return false; }
        setOperationMessage(QStringLiteral("已从文档创建作品，原件和校正记录均已保留。"));
        return true;
    }
    if (!hasOpenProject() || currentProjectId() != input.projectId) {
        *error = QStringLiteral("作品已关闭或切换，请重新开始导入。");
        return false;
    }
    auto next = m_draft;
    if (currentProjectType() == QStringLiteral("single_short")
        && (input.episodePlan.size() > 1 || (!input.episodePlan.isEmpty() && input.episodePlan.first().toMap().value("new").toBool()))) {
        *error = QStringLiteral("单集作品只能导入到本集。");
        return false;
    }
    const auto relative = QStringLiteral("media/originals/script-imports/%1/original.%2").arg(input.id, input.format);
    if (!applyScriptImport(&next, input, relative, error)) return false;
    QString storedRelative;
    if (!documents::archiveImportSource(currentProjectPath(), input, &storedRelative, error)) return false;
    // 先落盘原件，再把剧本与导入记录放进同一 SQLite 事务。
    // 提交失败保留当前内存草稿和原件副本；重试复用该副本，不会重复追加正文。
    if (!m_repository.saveDraft(next, error)) return false;
    m_autosaveTimer.stop();
    m_draft = next;
    m_qualityReport.clear();
    clearError();
    markSaved();
    emit draftChanged();
    emit episodeChanged();
    emit qualityReportChanged();
    refreshHistory();
    refreshStoryImpacts();
    setOperationMessage(QStringLiteral("文档已追加到选定剧集；导入前原稿、原文件和校正记录均已保留。"));
    return true;
}

} // 命名空间 sceneforge::project
