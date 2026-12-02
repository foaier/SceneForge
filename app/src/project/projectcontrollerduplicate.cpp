#include "projectcontroller.h"

#include "projectpackagejob.h"

namespace sceneforge::project {

void ProjectController::initializeProjectDuplicateJob()
{
    m_projectDuplicateJob = new ProjectPackageJob(this);
    connect(m_projectDuplicateJob, &ProjectPackageJob::changed, this, &ProjectController::projectDuplicateChanged);
    connect(m_projectDuplicateJob, &ProjectPackageJob::finished, this, [this] {
        const auto status = m_projectDuplicateJob->status();
        const auto state = status.value(QStringLiteral("state")).toString();
        if (state == QStringLiteral("completed")) {
            clearError();
            refreshProjects();
            setOperationMessage(QStringLiteral("已创建独立作品副本：%1。%2")
                .arg(m_projectDuplicateJob->restoredProject().name, m_projectDuplicateJob->contentsNotice()));
        } else if (state == QStringLiteral("cancelled")) {
            clearError();
            setOperationMessage(QStringLiteral("复制已取消，临时文件已清理；源作品保持不变。"));
        } else {
            setError(status.value(QStringLiteral("error")).toString());
        }
    });
}

bool ProjectController::projectDuplicateBusy() const
{
    return m_projectDuplicateJob && m_projectDuplicateJob->busy();
}

QVariantMap ProjectController::projectDuplicateStatus() const
{
    return m_projectDuplicateJob ? m_projectDuplicateJob->status() : QVariantMap{};
}

bool ProjectController::startProjectDuplicate(const QString& projectPath)
{
    if (!ensureNoPackageTask()) return false;
    if (hasOpenProject()) {
        setError(QStringLiteral("请先保存并关闭当前作品，再复制作品。"));
        return false;
    }
    cancelProjectRemoval();
    cancelPackageRestorePreview();
    clearError();
    setOperationMessage({});
    return m_projectDuplicateJob->start(ProjectDuplicateRequest{libraryRoot(), projectPath});
}

bool ProjectController::cancelProjectDuplicate()
{
    return m_projectDuplicateJob && m_projectDuplicateJob->cancel();
}

} // 命名空间 sceneforge::project
