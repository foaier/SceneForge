#include "projectpackagejob.h"

#include "projectpackageservice.h"
#include "projectpackagecontrol.h"
#include "projectpackageinspection.h"
#include "projectlifecycleservice.h"
#include "projectpackagerestorepreview.h"

#include <QElapsedTimer>
#include <QThread>
#include <QTimer>
#include <exception>
#include <utility>

namespace sceneforge::project {
ProjectPackageJob::ProjectPackageJob(QObject* parent, platform::TrashOperation trashOperation)
    : QObject(parent), m_trashOperation(std::move(trashOperation)) {}

ProjectPackageJob::~ProjectPackageJob()
{
    if (m_thread) {
        cancel();
        // 正常退出等待当前文件/数据库检查结束，不能强制终止持有文件句柄的线程。
        m_thread->wait();
    }
}

bool ProjectPackageJob::busy() const { return m_thread != nullptr; }

QVariantMap ProjectPackageJob::status() const
{
    return {{QStringLiteral("state"), m_state}, {QStringLiteral("phase"), m_phase},
        {QStringLiteral("percent"), m_percent}, {QStringLiteral("error"), m_error},
        {QStringLiteral("canCancel"), busy() && m_gate && m_gate->load() == Gate::Running}};
}

bool ProjectPackageJob::cancel()
{
    if (!busy() || !m_gate) return false;
    auto expected = Gate::Running;
    if (!m_gate->compare_exchange_strong(expected, Gate::Cancelled)) return false;
    m_state = QStringLiteral("cancelling");
    m_phase = m_operation == Operation::Preview ? QStringLiteral("正在取消范围检查")
        : m_operation == Operation::Remove ? QStringLiteral("正在取消移除，等待范围复核结束")
        : QStringLiteral("正在取消%1并清理临时文件").arg(m_action);
    emit changed();
    return true;
}

bool ProjectPackageJob::start(const PackageRestoreRequest& request)
{
    return startWork(Operation::Restore, [request](const ProjectPackageControl& control, Result* result) {
        result->succeeded = ProjectPackageService::restorePackage(request.packagePath, request.libraryRoot,
            &result->project, &result->error, request.projectName, &result->notice,
            request.manifestDigest, request.projectId, &control);
        if (result->succeeded) result->outputPath = result->project.path;
    });
}

bool ProjectPackageJob::start(const PackageCreateRequest& request)
{
    return startWork(Operation::Create, [request](const ProjectPackageControl& control, Result* result) {
        result->succeeded = ProjectPackageService::createPackage(request.project, request.packagePath,
            request.contents, &result->error, request.previewToken, &control);
        if (result->succeeded) result->outputPath = request.packagePath;
    });
}

bool ProjectPackageJob::start(const PackageRestorePreviewRequest& request)
{
    return startWork(Operation::Preview, [request](const ProjectPackageControl& control, Result* result) {
        result->preview = inspectPackageRestore(request.packagePath, request.libraryRoot,
            request.projectName, &result->error, &control);
        result->succeeded = !result->preview.isEmpty();
    });
}

bool ProjectPackageJob::start(const PackagePreviewRequest& request)
{
    return startWork(Operation::Preview, [request](const ProjectPackageControl& control, Result* result) {
        result->preview = inspectProjectPackage(request.project, request.contents, &result->error,
            control.cancelled, control.progress);
        result->succeeded = !result->preview.isEmpty();
    });
}

bool ProjectPackageJob::start(const RemovalBackupRequest& request)
{
    return startWork(Operation::Create, [request](const ProjectPackageControl& control, Result* result) {
        result->succeeded = ProjectLifecycleService::backupBeforeRemoval(request.libraryRoot,
            request.preview, request.parentDirectory, &result->outputPath, &result->error, &control);
    });
}

bool ProjectPackageJob::start(const RemovalPreviewRequest& request)
{
    return startWork(Operation::Preview, [request](const ProjectPackageControl& control, Result* result) {
        result->preview = ProjectLifecycleService::removalPreview(request.libraryRoot, request.projectPath,
            &result->error, &control);
        result->succeeded = !result->preview.isEmpty();
    });
}

bool ProjectPackageJob::start(const ProjectRemovalRequest& request)
{
    return startWork(Operation::Remove, [request, operation = m_trashOperation](const ProjectPackageControl& control, Result* result) {
        result->succeeded = ProjectLifecycleService::removeProject(request.libraryRoot, request.preview,
            &result->error, &control, operation);
    });
}

bool ProjectPackageJob::start(const ProjectDuplicateRequest& request)
{
    return startWork(Operation::Duplicate, [request](const ProjectPackageControl& control, Result* result) {
        result->succeeded = ProjectLifecycleService::duplicateProject(request.libraryRoot, request.projectPath,
            &result->project, &result->error, &control, &result->notice);
        if (result->succeeded) result->outputPath = result->project.path;
    });
}

bool ProjectPackageJob::startWork(Operation operation, const Work& work)
{
    if (busy()) return false;
    m_gate = std::make_shared<std::atomic<Gate>>(Gate::Running);
    const auto gate = m_gate;
    const auto generation = ++m_generation;
    const auto result = std::make_shared<Result>();
    m_operation = operation;
    m_action = operation == Operation::Preview ? QStringLiteral("预览")
        : operation == Operation::Duplicate ? QStringLiteral("复制")
        : operation == Operation::Remove ? QStringLiteral("移除")
        : operation == Operation::Create ? QStringLiteral("创建") : QStringLiteral("恢复");
    m_outputPath.clear();
    m_state = QStringLiteral("running");
    m_phase = operation == Operation::Preview ? QStringLiteral("准备范围检查")
        : operation == Operation::Duplicate ? QStringLiteral("准备复制作品")
        : operation == Operation::Remove ? QStringLiteral("准备复核并移除作品")
        : QStringLiteral("准备%1资料包").arg(m_action);
    m_error.clear();
    m_notice.clear();
    m_restored = {};
    m_preview.clear();
    m_percent = 0;
    m_thread = QThread::create([this, work, gate, result, generation, operation] {
        QElapsedTimer interval;
        interval.start();
        QString lastPhase;
        int lastPercent = -2;
        ProjectPackageControl control;
        control.cancelled = [gate] { return gate->load() == Gate::Cancelled; };
        control.beginPublish = [gate] {
            auto expected = Gate::Running;
            return gate->compare_exchange_strong(expected, Gate::Publishing);
        };
        control.progress = [this, generation, &interval, &lastPhase, &lastPercent](const QString& phase, int percent) {
            if (lastPhase == phase && interval.elapsed() < 50 && (percent != 100 || lastPercent == 100)) return;
            lastPhase = phase;
            lastPercent = percent;
            interval.restart();
            QMetaObject::invokeMethod(this, [this, generation, phase, percent] {
                if (generation != m_generation || !busy() || m_state == QStringLiteral("cancelling")) return;
                m_phase = phase;
                m_percent = percent;
                emit changed();
            }, Qt::QueuedConnection);
        };
        try {
            work(control, result.get());
        } catch (const std::exception&) {
            result->error = operation == Operation::Remove
                ? QStringLiteral("移除过程中发生异常，请核对原位置与系统回收站后重新检查范围。")
                : QStringLiteral("资料包组件异常，未报告成功；请检查目标位置后重新预览。");
        } catch (...) {
            result->error = operation == Operation::Remove
                ? QStringLiteral("移除结果未知，请核对原位置与系统回收站后重新检查范围。")
                : QStringLiteral("资料包组件发生未知错误，请检查目标位置后重新预览。");
        }
    });
    m_thread->setParent(this);
    connect(m_thread, &QThread::finished, this, [this, result] {
        auto* completedThread = m_thread;
        m_thread = nullptr;
        completedThread->deleteLater();
        m_restored = result->project;
        m_notice = result->notice;
        m_outputPath = result->outputPath;
        m_error = result->error;
        // 只读预览到界面接收结果前都可取消，不能让迟到的成功结果复活旧确认。
        if (m_operation == Operation::Preview && m_gate->load() == Gate::Cancelled) {
            m_state = QStringLiteral("cancelled");
            m_phase = QStringLiteral("范围检查已取消");
            m_error.clear();
        } else if (result->succeeded) {
            m_preview = result->preview;
            m_state = QStringLiteral("completed");
            m_phase = m_action + QStringLiteral("完成");
            m_percent = 100;
        } else if (m_gate->load() == Gate::Cancelled && m_error == (m_operation == Operation::Remove
                ? QStringLiteral("作品移除已取消。") : m_operation == Operation::Duplicate
                ? QStringLiteral("作品复制已取消。") : QStringLiteral("资料包%1已取消。").arg(m_action))) {
            m_state = QStringLiteral("cancelled");
            m_phase = m_operation == Operation::Remove ? QStringLiteral("移除已取消，尚未调用系统回收站")
                : m_action + QStringLiteral("已取消，临时文件已清理");
            m_error.clear();
        } else {
            m_state = QStringLiteral("failed");
            m_phase = m_action + QStringLiteral("失败");
        }
        emit finished();
        emit changed();
    });
    // 先让界面进入运行状态；同一轮事件中的取消也能在任何文件操作前生效。
    QTimer::singleShot(0, m_thread, [thread = m_thread] { thread->start(); });
    emit changed();
    return true;
}

} // 命名空间 sceneforge::project
