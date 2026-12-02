#include "documentexportcontroller.h"
#include "exportfilepublisher.h"
#include "../project/projectcontroller.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace sceneforge::documents {

DocumentExportController::DocumentExportController(project::ProjectController* project, QObject* parent,
                                                   const QString& workerPath, int timeoutMs)
    : QObject(parent), m_project(project), m_workerPath(workerPath), m_timeoutMs(timeoutMs)
{
    if (m_workerPath.isEmpty()) {
        m_workerPath = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("SceneForgeExportWorker"));
#ifdef Q_OS_WIN
        m_workerPath += QStringLiteral(".exe");
#endif
    }
    m_timeout.setSingleShot(true);
    m_worker.setStandardOutputFile(QProcess::nullDevice());
    m_worker.setStandardErrorFile(QProcess::nullDevice());
    connect(&m_worker, &QProcess::finished, this, &DocumentExportController::finish);
    connect(&m_worker, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (m_state == QStringLiteral("rendering") && error == QProcess::FailedToStart)
            fail(QStringLiteral("无法启动导出组件，请检查安装是否完整。"));
    });
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        if (m_state != QStringLiteral("rendering")) return;
        fail(QStringLiteral("导出超时，已停止任务；请缩小范围后重试。"));
        m_worker.kill();
    });
    connect(m_project, &project::ProjectController::projectChanged, this, [this] {
        if (m_projectId != m_project->currentProjectId()) cancel();
    });
}

DocumentExportController::~DocumentExportController()
{
    m_worker.disconnect(this);
    if (m_worker.state() != QProcess::NotRunning) { m_worker.kill(); m_worker.waitForFinished(3000); }
}

bool DocumentExportController::canExport() const
{
    return m_state == QStringLiteral("preview") && m_acknowledged && !m_snapshot.isEmpty();
}
void DocumentExportController::setAcknowledged(bool value) { m_acknowledged = value; emit changed(); }
void DocumentExportController::fail(const QString& message)
{
    m_timeout.stop();
    m_error = message;
    m_state = QStringLiteral("failed");
    emit changed();
}

bool DocumentExportController::prepare(const QVariantMap& options)
{
    if (m_worker.state() != QProcess::NotRunning) {
        m_error = QStringLiteral("请等待或取消当前导出。"); emit changed(); return false;
    }
    m_snapshot.clear();
    m_acknowledged = false;
    m_output = QUrl();
    m_error.clear();
    m_options = options;
    const auto format = options.value("format").toString();
    if (format != QStringLiteral("pdf") && format != QStringLiteral("docx") && format != QStringLiteral("fountain") && format != QStringLiteral("fdx")) {
        fail(QStringLiteral("请选择 PDF 阅读稿、DOCX 可编辑稿、Fountain 或 FDX 交换稿。")); return false;
    }
    m_snapshot = m_project->scriptExportSnapshot(options, &m_error);
    if (m_snapshot.isEmpty()) { fail(m_error); return false; }
    m_projectId = m_project->currentProjectId();
    m_state = QStringLiteral("preview");
    emit changed();
    return true;
}

bool DocumentExportController::exportTo(const QUrl& destination)
{
    if (!canExport() || m_worker.state() != QProcess::NotRunning) {
        m_error = QStringLiteral("请先生成预览并核对交付范围。"); emit changed(); return false;
    }
    const QFileInfo info(destination.toLocalFile());
    if (!destination.isLocalFile() || info.suffix().toLower() != m_options.value("format").toString()
        || info.exists() || info.isSymLink() || !QFileInfo(info.absolutePath()).isDir()) {
        m_error = QStringLiteral("请选择已有目录中的新文件名，扩展名须与所选格式一致；已有文件不会覆盖。");
        emit changed(); return false;
    }
    QString error;
    const auto current = m_project->scriptExportSnapshot(m_options, &error);
    if (m_project->currentProjectId() != m_projectId || current != m_snapshot) {
        m_acknowledged = false;
        m_error = QStringLiteral("作品或所选版本在预览后发生变化，请重新生成预览并核对。");
        emit changed(); return false;
    }
    m_temporary = std::make_unique<QTemporaryDir>(QDir::tempPath() + QStringLiteral("/SceneForge-export-XXXXXX"));
    if (!m_temporary->isValid()) { fail(QStringLiteral("无法创建导出临时目录。")); return false; }
    const auto bytes = QJsonDocument::fromVariant(m_snapshot.value("document")).toJson(QJsonDocument::Compact);
    QSaveFile request(m_temporary->filePath(QStringLiteral("document.json")));
    if (bytes.size() > 32 * 1024 * 1024 || !request.open(QIODevice::WriteOnly)
        || request.write(bytes) != bytes.size() || !request.commit()) {
        fail(QStringLiteral("无法保存本次导出快照。")); return false;
    }
    m_destination = destination;
    m_state = QStringLiteral("rendering");
    m_error.clear();
    m_worker.start(m_workerPath, {m_options.value("format").toString(), request.fileName(),
        m_temporary->filePath(QStringLiteral("output.") + m_options.value("format").toString()),
        m_temporary->filePath(QStringLiteral("result.json"))});
    m_timeout.start(m_timeoutMs);
    emit changed();
    return true;
}

void DocumentExportController::finish(int exitCode, QProcess::ExitStatus status)
{
    m_timeout.stop();
    if (m_state != QStringLiteral("rendering")) return;
    if (status != QProcess::NormalExit || exitCode != 0) { fail(QStringLiteral("导出进程未完成，未发布输出文件。")); return; }
    QFile report(m_temporary->filePath(QStringLiteral("result.json")));
    if (!report.open(QIODevice::ReadOnly) || report.size() > 4096) { fail(QStringLiteral("无法读取导出结果。")); return; }
    const auto result = QJsonDocument::fromJson(report.read(4096)).object();
    // Windows 上读取句柄会阻止删除目录，必须在清理本次快照前释放。
    report.close();
    if (result.value("version").toInt() != 1 || !result.value("error").isString()) {
        fail(QStringLiteral("导出组件返回了无效结果。")); return;
    }
    if (!result.value("error").toString().isEmpty()) { fail(result.value("error").toString()); return; }
    QString error;
    if (!publishExportFile(m_temporary->filePath(QStringLiteral("output.") + m_options.value("format").toString()),
                           m_destination.toLocalFile(), &error)) { fail(error); return; }
    m_state = QStringLiteral("completed");
    m_output = m_destination;
    m_temporary.reset();
    emit changed();
}

void DocumentExportController::cancel()
{
    m_timeout.stop();
    m_worker.kill();
    m_state = QStringLiteral("cancelled");
    m_acknowledged = false;
    m_snapshot.clear();
    m_error.clear();
    emit changed();
}

} // 命名空间 sceneforge::documents
