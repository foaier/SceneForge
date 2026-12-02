#include "projectcontroller.h"

#include "projectlifecycleservice.h"
#include "projectpackagejob.h"

#include <QDir>
#include <QFileInfo>
#include <utility>

namespace sceneforge::project {

bool ProjectController::previewProjectRemoval(const QString& projectPath)
{
    if (!ensureNoPackageTask()) return false;
    cancelProjectRemoval();
    if (hasOpenProject()) {
        setError(QStringLiteral("请先保存并关闭当前作品，再查看移除范围。"));
        return false;
    }
    QString error;
    m_projectRemovalPreview = ProjectLifecycleService::removalPreview(libraryRoot(), projectPath, &error);
    m_removalLibraryRoot = libraryRoot();
    emit projectRemovalPreviewChanged();
    if (m_projectRemovalPreview.isEmpty()) {
        setError(error);
        return false;
    }
    clearError();
    return true;
}

void ProjectController::cancelProjectRemoval()
{
    cancelProjectRemovalTask();
    cancelRemovalPreview();
    cancelRemovalBackup();
    m_removalBackupContext.clear();
    m_removalLibraryRoot.clear();
    m_removalBackupNeedsReview = false;
    m_projectRemovalPreview.clear();
    emit projectRemovalPreviewChanged();
}

bool ProjectController::backupProjectBeforeRemoval(const QString& parentDirectory)
{
    if (!ensureNoPackageTask()) return false;
    if (hasOpenProject() || m_projectRemovalPreview.isEmpty()) {
        setError(QStringLiteral("请先关闭作品并查看移除范围。"));
        return false;
    }
    QString packagePath;
    QString error;
    m_removalBackupNeedsReview = true;
    m_projectRemovalPreview.remove(QStringLiteral("backupPath"));
    emit projectRemovalPreviewChanged();
    if (!ProjectLifecycleService::backupBeforeRemoval(libraryRoot(), m_projectRemovalPreview,
                                                       parentDirectory, &packagePath, &error)) {
        setError(error.isEmpty() ? QStringLiteral("移除前资料包未能创建；原作品保持不变。")
                                 : error);
        return false;
    }
    clearError();
    m_removalBackupNeedsReview = false;
    m_projectRemovalPreview.insert(QStringLiteral("backupPath"), packagePath);
    emit projectRemovalPreviewChanged();
    setOperationMessage(QStringLiteral("移除前资料包已创建：") + packagePath);
    return true;
}

bool ProjectController::confirmProjectRemoval()
{
    if (!ensureNoPackageTask()) return false;
    if (m_removalBackupNeedsReview) {
        setError(QStringLiteral("移除前备份未完成，请重试备份或重新检查移除范围后再决定。"));
        return false;
    }
    if (hasOpenProject() || m_projectRemovalPreview.isEmpty()) {
        setError(QStringLiteral("请先关闭作品并查看移除范围。"));
        return false;
    }
    QString error;
    if (!ProjectLifecycleService::removeProject(libraryRoot(), m_projectRemovalPreview, &error)) {
        setError(error.isEmpty() ? QStringLiteral("作品未能移到系统回收站；原作品保持不变。")
                                 : error);
        return false;
    }
    clearError();
    cancelProjectRemoval();
    refreshProjects();
    setOperationMessage(QStringLiteral("作品及其目录已移到系统回收站。"));
    return true;
}

void ProjectController::initializeRemovalBackupJob()
{
    m_removalBackupJob = new ProjectPackageJob(this);
    connect(m_removalBackupJob, &ProjectPackageJob::changed, this, &ProjectController::removalBackupChanged);
    connect(m_removalBackupJob, &ProjectPackageJob::finished, this, [this] {
        const auto state = m_removalBackupJob->status().value(QStringLiteral("state")).toString();
        if (state == QStringLiteral("completed")) {
            clearError();
            const auto path = m_removalBackupJob->outputPath();
            // 结果只属于启动时的移除预览；关闭窗口后不得重新激活旧移除确认。
            if (!m_removalBackupContext.isEmpty() && !hasOpenProject() && m_removalLibraryRoot == libraryRoot()
                && m_projectRemovalPreview.value(QStringLiteral("id")) == m_removalBackupContext.value(QStringLiteral("id"))
                && m_projectRemovalPreview.value(QStringLiteral("token")) == m_removalBackupContext.value(QStringLiteral("token"))) {
                m_projectRemovalPreview.insert(QStringLiteral("backupPath"), path);
                m_removalBackupNeedsReview = false;
                emit projectRemovalPreviewChanged();
            }
            setOperationMessage(QStringLiteral("移除前资料包已创建：%1。原作品已保留，是否移除仍需单独确认。").arg(path));
        } else if (state == QStringLiteral("cancelled")) {
            clearError();
            setOperationMessage(QStringLiteral("移除前备份已取消，临时文件已清理；原作品保持不变。"));
        } else {
            setError(m_removalBackupJob->status().value(QStringLiteral("error")).toString());
        }
        m_removalBackupContext.clear();
        emit projectRemovalPreviewChanged();
    });
    connect(this, &ProjectController::projectChanged, this, [this] {
        if (hasOpenProject() && !m_removalLibraryRoot.isEmpty()) cancelProjectRemoval();
    });
    connect(this, &ProjectController::libraryChanged, this, [this] {
        if (!m_removalLibraryRoot.isEmpty() && m_removalLibraryRoot != libraryRoot()) cancelProjectRemoval();
    });
}

bool ProjectController::removalBackupBusy() const
{
    return m_removalBackupJob && m_removalBackupJob->busy();
}

QVariantMap ProjectController::removalBackupStatus() const
{
    return m_removalBackupJob ? m_removalBackupJob->status() : QVariantMap{};
}

bool ProjectController::startRemovalBackup(const QUrl& parentDirectory)
{
    if (!ensureNoPackageTask()) return false;
    if (hasOpenProject() || m_projectRemovalPreview.isEmpty() || m_removalLibraryRoot != libraryRoot()) {
        setError(QStringLiteral("请先关闭作品并查看移除范围。"));
        return false;
    }
    const auto parent = QFileInfo(parentDirectory.toLocalFile()).canonicalFilePath();
    const auto source = QFileInfo(m_projectRemovalPreview.value(QStringLiteral("path")).toString()).canonicalFilePath();
    if (!parentDirectory.isLocalFile() || parent.isEmpty() || source.isEmpty()
        || !QFileInfo(parent).isDir() || !QFileInfo(parent).isWritable()
        || parent.compare(source, Qt::CaseInsensitive) == 0
        || parent.startsWith(source + QLatin1Char('/'), Qt::CaseInsensitive)) {
        m_removalBackupNeedsReview = true;
        emit projectRemovalPreviewChanged();
        setError(QStringLiteral("请选择作品目录之外可写的备份位置。"));
        return false;
    }
    m_removalBackupContext = m_projectRemovalPreview;
    m_projectRemovalPreview.remove(QStringLiteral("backupPath"));
    m_removalBackupNeedsReview = true;
    emit projectRemovalPreviewChanged();
    clearError();
    setOperationMessage({});
    return m_removalBackupJob->start(RemovalBackupRequest{libraryRoot(), m_removalBackupContext, parent});
}

bool ProjectController::cancelRemovalBackup()
{
    return m_removalBackupJob && m_removalBackupJob->cancel();
}

void ProjectController::initializeRemovalPreviewJob()
{
    m_removalPreviewJob = new ProjectPackageJob(this);
    connect(m_removalPreviewJob, &ProjectPackageJob::changed, this, &ProjectController::removalPreviewChanged);
    connect(m_removalPreviewJob, &ProjectPackageJob::finished, this, [this] {
        const auto context = m_removalPreviewContext;
        m_removalPreviewContext.clear();
        // 关闭窗口或主动取消已废弃上下文，迟到结果不能重新允许移除。
        if (context.isEmpty()) return;
        const auto state = m_removalPreviewJob->status().value(QStringLiteral("state")).toString();
        if (state != QStringLiteral("completed")) {
            setError(m_removalPreviewJob->status().value(QStringLiteral("error")).toString());
            return;
        }
        const auto path = context.value(QStringLiteral("path")).toString();
        if (hasOpenProject() || context.value(QStringLiteral("libraryRoot")).toString() != libraryRoot()
            || QFileInfo(libraryRoot()).canonicalFilePath() != libraryRoot()
            || QFileInfo(path).canonicalFilePath() != path || QFileInfo(path).isSymLink()
            || !QFileInfo(path + QStringLiteral("/project.sqlite")).isFile()) {
            m_removalPreviewError = QStringLiteral("作品位置或资料库已变化，请重新检查移除范围。");
            setError(m_removalPreviewError);
            return;
        }
        m_projectRemovalPreview = m_removalPreviewJob->preview();
        m_removalBackupNeedsReview = false;
        clearError();
        emit projectRemovalPreviewChanged();
    });
}

bool ProjectController::removalPreviewBusy() const
{
    return m_removalPreviewJob && m_removalPreviewJob->busy();
}

QVariantMap ProjectController::removalPreviewStatus() const
{
    auto status = m_removalPreviewJob ? m_removalPreviewJob->status() : QVariantMap{};
    if (!m_removalPreviewError.isEmpty()) {
        status.insert(QStringLiteral("state"), QStringLiteral("failed"));
        status.insert(QStringLiteral("phase"), QStringLiteral("检查结果已失效"));
        status.insert(QStringLiteral("error"), m_removalPreviewError);
    }
    return status;
}

bool ProjectController::startRemovalPreview(const QString& projectPath)
{
    if (!ensureNoPackageTask()) return false;
    cancelProjectRemoval();
    m_removalPreviewError.clear();
    if (hasOpenProject()) {
        setError(QStringLiteral("请先保存并关闭当前作品，再查看移除范围。"));
        return false;
    }
    const auto path = QFileInfo(projectPath).canonicalFilePath();
    if (projectPath.isEmpty() || path.isEmpty() || QFileInfo(projectPath).isSymLink()
        || !QFileInfo(path).isDir() || QFileInfo(path).dir().canonicalPath() != libraryRoot()) {
        setError(QStringLiteral("请选择当前资料库中的有效作品目录，再检查移除范围。"));
        return false;
    }
    m_removalLibraryRoot = libraryRoot();
    m_removalPreviewContext = {{QStringLiteral("libraryRoot"), libraryRoot()}, {QStringLiteral("path"), path}};
    clearError();
    setOperationMessage({});
    return m_removalPreviewJob->start(RemovalPreviewRequest{libraryRoot(), path});
}

bool ProjectController::cancelRemovalPreview()
{
    m_removalPreviewContext.clear();
    const bool cancelled = m_removalPreviewJob && m_removalPreviewJob->cancel();
    if (cancelled) {
        clearError();
        setOperationMessage(QStringLiteral("移除范围检查已取消，请重新检查后再决定；作品尚未移除。"));
    }
    return cancelled;
}

void ProjectController::initializeProjectRemovalJob(platform::TrashOperation trashOperation)
{
    m_projectRemovalJob = new ProjectPackageJob(this, std::move(trashOperation));
    connect(m_projectRemovalJob, &ProjectPackageJob::changed, this, &ProjectController::projectRemovalChanged);
    connect(m_projectRemovalJob, &ProjectPackageJob::finished, this, [this] {
        const auto state = m_projectRemovalJob->status().value(QStringLiteral("state")).toString();
        // 任务消费一次确认，失败或取消后也不能恢复旧删除权限。
        cancelProjectRemoval();
        refreshProjects();
        if (state == QStringLiteral("completed")) {
            clearError();
            setOperationMessage(QStringLiteral("作品及其目录已移到系统回收站。"));
        } else if (state == QStringLiteral("cancelled")) {
            clearError();
            setOperationMessage(QStringLiteral("移除已取消，尚未调用系统回收站；请重新检查范围后再决定。"));
        } else {
            setError(m_projectRemovalJob->status().value(QStringLiteral("error")).toString());
        }
    });
}

bool ProjectController::projectRemovalBusy() const
{
    return m_projectRemovalJob && m_projectRemovalJob->busy();
}

QVariantMap ProjectController::projectRemovalStatus() const
{
    return m_projectRemovalJob ? m_projectRemovalJob->status() : QVariantMap{};
}

bool ProjectController::startProjectRemoval()
{
    if (!ensureNoPackageTask()) return false;
    if (m_removalBackupNeedsReview) {
        setError(QStringLiteral("移除前备份未完成，请重试备份或重新检查移除范围后再决定。"));
        return false;
    }
    if (hasOpenProject() || m_projectRemovalPreview.isEmpty() || m_removalLibraryRoot != libraryRoot()) {
        setError(QStringLiteral("请先关闭作品并重新检查移除范围。"));
        return false;
    }
    const ProjectRemovalRequest request{libraryRoot(), m_projectRemovalPreview};
    cancelProjectRemoval();
    clearError();
    setOperationMessage({});
    return m_projectRemovalJob->start(request);
}

bool ProjectController::cancelProjectRemovalTask()
{
    return m_projectRemovalJob && m_projectRemovalJob->cancel();
}

} // 命名空间 sceneforge::project
