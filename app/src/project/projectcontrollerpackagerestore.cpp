#include "projectcontroller.h"

#include "projectpackagerestorepreview.h"
#include "projectpackagejob.h"

#include <QDir>
#include <QFileInfo>

namespace sceneforge::project {

QVariantMap ProjectController::packageRestorePreview() const { return m_packageRestorePreview; }

void ProjectController::cancelPackageRestorePreview()
{
    m_packageRestorePreviewContext.clear();
    if (m_packageRestorePreviewJob && m_packageRestorePreviewJob->cancel()) {
        clearError();
        setOperationMessage(QStringLiteral("恢复预览已取消，未创建副本；请重新预览后再确认。"));
    }
    if (m_packageRestorePreview.isEmpty()) return;
    m_packageRestorePreview.clear();
    emit packageRestorePreviewChanged();
}

bool ProjectController::preparePackageRestorePreview(const QUrl& packageDirectory,
                                                       const QUrl& destination,
                                                       QString* canonicalSource, QString* canonicalDestination)
{
    if (!ensureNoPackageTask()) return false;
    cancelPackageRestorePreview();
    m_packageRestorePreviewError.clear();
    if (hasOpenProject()) {
        setError(QStringLiteral("请先关闭当前作品，再恢复资料包。"));
        return false;
    }
    const auto source = QFileInfo(packageDirectory.toLocalFile()).canonicalFilePath();
    const auto targetRoot = QFileInfo(destination.toLocalFile()).canonicalFilePath();
    if (!packageDirectory.isLocalFile() || !destination.isLocalFile()
        || source.isEmpty() || targetRoot.isEmpty() || !QFileInfo(source).isDir()
        || !QFileInfo(targetRoot).isDir() || !QFileInfo(targetRoot).isWritable()
        || source.compare(targetRoot, Qt::CaseInsensitive) == 0
        || targetRoot.startsWith(source + QLatin1Char('/'), Qt::CaseInsensitive)) {
        setError(QStringLiteral("请选择有效资料包和包目录之外可写的恢复位置。"));
        return false;
    }
    *canonicalSource = source;
    *canonicalDestination = targetRoot;
    return true;
}

bool ProjectController::previewPackageRestore(const QUrl& packageDirectory,
                                               const QUrl& destination, const QString& name)
{
    QString source;
    QString targetRoot;
    if (!preparePackageRestorePreview(packageDirectory, destination, &source, &targetRoot)) return false;
    QString error;
    m_packageRestorePreview = inspectPackageRestore(source, targetRoot, name, &error);
    if (m_packageRestorePreview.isEmpty()) {
        setError(error);
        return false;
    }
    clearError();
    emit packageRestorePreviewChanged();
    return true;
}

bool ProjectController::confirmPackageRestore()
{
    if (!ensureNoPackageTask()) return false;
    if (hasOpenProject() || m_packageRestorePreview.isEmpty()) {
        cancelPackageRestorePreview();
        setError(QStringLiteral("恢复预览已失效，请重新预览并确认。"));
        return false;
    }
    const auto preview = m_packageRestorePreview;
    const auto destination = preview.value(QStringLiteral("libraryRoot")).toString();
    ProjectInfo restored;
    QString error;
    QString notice;
    // 预览只可消费一次；失败后必须重新查看范围，不能重用旧目标。
    cancelPackageRestorePreview();
    if (!ProjectPackageService::restorePackage(preview.value(QStringLiteral("packagePath")).toString(),
            destination, &restored, &error, preview.value(QStringLiteral("projectName")).toString(),
            &notice, preview.value(QStringLiteral("token")).toString(),
            preview.value(QStringLiteral("projectId")).toString())) {
        setError(error);
        return false;
    }
    // 成功发布后才切换资料库；切换失败也保留已生成的副本并告知真实位置。
    const bool switched = setLibraryRoot(destination);
    setOperationMessage(QStringLiteral("资料包已恢复为独立作品副本：%1。保存位置：%2。%3%4")
        .arg(restored.name, restored.path, notice,
             switched ? QString() : QStringLiteral(" 当前资料库切换失败，请从上述恢复位置打开副本。")));
    return true;
}

void ProjectController::initializePackageRestoreJob()
{
    m_packageRestoreJob = new ProjectPackageJob(this);
    connect(m_packageRestoreJob, &ProjectPackageJob::changed,
            this, &ProjectController::packageRestoreChanged);
    connect(m_packageRestoreJob, &ProjectPackageJob::finished, this, [this] {
        const auto state = m_packageRestoreJob->status().value(QStringLiteral("state")).toString();
        if (state == QStringLiteral("completed")) {
            const auto restored = m_packageRestoreJob->restoredProject();
            const bool switched = setLibraryRoot(QFileInfo(restored.path).absolutePath());
            setOperationMessage(QStringLiteral("资料包已恢复为独立作品副本：%1。保存位置：%2。%3%4")
                .arg(restored.name, restored.path, m_packageRestoreJob->contentsNotice(),
                    switched ? QString() : QStringLiteral(" 当前资料库切换失败，请从上述位置打开副本。")));
        } else if (state == QStringLiteral("cancelled")) {
            clearError();
            setOperationMessage(QStringLiteral("恢复已取消，临时副本已清理；原资料包保持不变。"));
        } else {
            setError(m_packageRestoreJob->status().value(QStringLiteral("error")).toString());
        }
    });
}

bool ProjectController::packageRestoreBusy() const
{
    return m_packageRestoreJob && m_packageRestoreJob->busy();
}

QVariantMap ProjectController::packageRestoreStatus() const
{
    return m_packageRestoreJob ? m_packageRestoreJob->status() : QVariantMap{};
}

bool ProjectController::ensureNoPackageTask()
{
    if (m_audioIoBusy) {
        setError(QStringLiteral("声音素材正在生成、读取、导入、流式试听或对照画面，请等待完成或取消后再操作作品。"));
        return false;
    }
    if (!packageRestoreBusy() && !packageCreateBusy() && !packagePreviewBusy()
        && !removalBackupBusy() && !removalPreviewBusy() && !packageRestorePreviewBusy()
        && !projectRemovalBusy() && !projectDuplicateBusy()) return true;
    setError(QStringLiteral("资料包或作品管理任务正在执行，请等待完成或取消后再操作作品资料库。"));
    return false;
}

bool ProjectController::startPackageRestore()
{
    if (!ensureNoPackageTask()) return false;
    if (hasOpenProject() || m_packageRestorePreview.isEmpty()) {
        cancelPackageRestorePreview();
        setError(QStringLiteral("恢复预览已失效，请重新预览并确认。"));
        return false;
    }
    const auto preview = m_packageRestorePreview;
    const PackageRestoreRequest request{
        preview.value(QStringLiteral("packagePath")).toString(),
        preview.value(QStringLiteral("libraryRoot")).toString(),
        preview.value(QStringLiteral("projectName")).toString(),
        preview.value(QStringLiteral("token")).toString(),
        preview.value(QStringLiteral("projectId")).toString()
    };
    cancelPackageRestorePreview();
    clearError();
    setOperationMessage({});
    return m_packageRestoreJob->start(request);
}

bool ProjectController::cancelPackageRestore()
{
    return m_packageRestoreJob && m_packageRestoreJob->cancel();
}

void ProjectController::initializePackageRestorePreviewJob()
{
    m_packageRestorePreviewJob = new ProjectPackageJob(this);
    connect(m_packageRestorePreviewJob, &ProjectPackageJob::changed,
            this, &ProjectController::packageRestorePreviewTaskChanged);
    connect(m_packageRestorePreviewJob, &ProjectPackageJob::finished, this, [this] {
        const auto context = m_packageRestorePreviewContext;
        m_packageRestorePreviewContext.clear();
        // 取消、改选或关闭窗口已清除上下文，迟到结果不能重新激活恢复确认。
        if (context.isEmpty()) return;
        if (m_packageRestorePreviewJob->status().value(QStringLiteral("state")) != QStringLiteral("completed")) {
            setError(m_packageRestorePreviewJob->status().value(QStringLiteral("error")).toString());
            return;
        }
        const auto source = context.value(QStringLiteral("source")).toString();
        const auto destination = context.value(QStringLiteral("destination")).toString();
        const auto preview = m_packageRestorePreviewJob->preview();
        const QFileInfo target(preview.value(QStringLiteral("targetPath")).toString());
        const QFileInfo manifest(QDir(source).filePath(QStringLiteral("manifest.json")));
        if (hasOpenProject() || libraryRoot() != context.value(QStringLiteral("libraryRoot")).toString()
            || QFileInfo(source).canonicalFilePath() != source || !QFileInfo(source).isDir()
            || !manifest.isFile() || manifest.isSymLink()
            || QFileInfo(destination).canonicalFilePath() != destination || !QFileInfo(destination).isDir()
            || !QFileInfo(destination).isWritable() || target.exists() || target.isSymLink()) {
            m_packageRestorePreviewError = QStringLiteral("资料包、恢复位置或作品上下文已变化，请重新预览。");
            setError(m_packageRestorePreviewError);
            return;
        }
        m_packageRestorePreview = preview;
        clearError();
        emit packageRestorePreviewChanged();
    });
}

bool ProjectController::packageRestorePreviewBusy() const
{
    return m_packageRestorePreviewJob && m_packageRestorePreviewJob->busy();
}

QVariantMap ProjectController::packageRestorePreviewStatus() const
{
    auto status = m_packageRestorePreviewJob ? m_packageRestorePreviewJob->status() : QVariantMap{};
    if (!m_packageRestorePreviewError.isEmpty()) {
        status.insert(QStringLiteral("state"), QStringLiteral("failed"));
        status.insert(QStringLiteral("phase"), QStringLiteral("恢复预览已失效"));
        status.insert(QStringLiteral("error"), m_packageRestorePreviewError);
    }
    return status;
}

bool ProjectController::startPackageRestorePreview(const QUrl& packageDirectory,
                                                    const QUrl& destination, const QString& name)
{
    QString source;
    QString targetRoot;
    if (!preparePackageRestorePreview(packageDirectory, destination, &source, &targetRoot)) return false;
    m_packageRestorePreviewContext = {{QStringLiteral("source"), source},
        {QStringLiteral("destination"), targetRoot}, {QStringLiteral("libraryRoot"), libraryRoot()}};
    clearError();
    setOperationMessage({});
    return m_packageRestorePreviewJob->start(PackageRestorePreviewRequest{source, targetRoot, name});
}

} // 命名空间 sceneforge::project
