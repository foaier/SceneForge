#include "videoproxycontroller.h"
#include "../project/projectcontroller.h"

namespace sceneforge::media {
bool VideoProxyController::inspectCleanup(const QVariantMap& baseline)
{
    if (busy()) return false;
    reset();
    project::ProjectInfo info; project::ProjectDraft draft; QString error;
    if (!m_projects->captureEditSequence(baseline, &info, &draft, &error)) return fail(error);
    if (!m_projects->beginAudioIo()) return fail(m_projects->errorMessage());
    m_baseline = baseline; m_invalidated = false; m_discarded = false;
    m_cancelled = std::make_shared<std::atomic_bool>(false); m_result = std::make_shared<Result>();
    m_result->cleanup = true;
    m_thread = QThread::create([root = projectVideoProxyRoot(info.path), cancelled = m_cancelled, result = m_result] {
        try { result->success = inspectVideoProxyCleanup(root, *cancelled, &result->cleanupPlan, &result->error); }
        catch (...) { result->error = QStringLiteral("旧代理检查异常，未清理任何副本。"); }
    });
    connect(m_thread, &QThread::finished, this, &VideoProxyController::finish);
    m_status = "cleanup_checking"; m_message = QStringLiteral("正在核验旧代理归属、当前引用和可释放空间，可取消…");
    m_thread->start(); emit changed(); return true;
}
bool VideoProxyController::clean(bool confirmed)
{
    if (busy()) return false;
    if (!confirmed || m_status != "cleanup_review" || m_cleanup.entries.isEmpty())
        return fail(QStringLiteral("请先检查旧代理并确认清理范围。"));
    project::ProjectInfo info; project::ProjectDraft draft; QString error;
    if (!m_projects->captureEditSequence(m_baseline, &info, &draft, &error)) return fail(error);
    if (projectVideoProxyRoot(info.path) != m_cleanup.root) return fail(QStringLiteral("作品代理位置已变化，请重新检查。"));
    if (!m_projects->beginAudioIo()) return fail(m_projects->errorMessage());
    m_cancelled = std::make_shared<std::atomic_bool>(false); m_result = std::make_shared<Result>();
    m_result->cleanup = true; m_result->cleanupWrite = true;
    m_thread = QThread::create([plan = m_cleanup, cancelled = m_cancelled, result = m_result] {
        try { result->success = cleanVideoProxies(plan, *cancelled, &result->cleanupResult, &result->error); }
        catch (...) { result->error = QStringLiteral("旧代理清理异常，请重新检查目录；已完成的清理不恢复。"); }
    });
    connect(m_thread, &QThread::finished, this, &VideoProxyController::finish);
    m_status = "cleaning"; m_message = QStringLiteral("正在重新核验并清理旧代理；取消会保留已完成的清理…");
    m_thread->start(); emit changed(); return true;
}
} // 命名空间 sceneforge::media
