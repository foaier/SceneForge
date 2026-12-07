#include "mediatemporarycleanupcontroller.h"

namespace sceneforge::media {
MediaTemporaryCleanupController::MediaTemporaryCleanupController(const QString& root, QObject* parent)
    : QObject(parent), m_root(root), m_message(QStringLiteral("可检查并回收已结束任务留下的临时媒体副本。")) {}
MediaTemporaryCleanupController::~MediaTemporaryCleanupController()
{
    if (m_thread) { m_cancelled->store(true); m_thread->wait(); delete m_thread; }
}
bool MediaTemporaryCleanupController::start()
{
    if (busy()) return false;
    m_report.clear(); m_cancelled = std::make_shared<std::atomic_bool>(false);
    m_result = std::make_shared<platform::MediaTemporaryCleanupResult>();
    m_thread = QThread::create([root=m_root, cancelled=m_cancelled, result=m_result] {
        try { *result = platform::cleanupMediaTemporaryDirectories(root, *cancelled); }
        catch (...) { result->complete = false; result->error = QStringLiteral("临时媒体清理异常结束，未确认完成，可重试检查剩余目录。"); }
    });
    connect(m_thread, &QThread::finished, this, [this] {
        m_thread->deleteLater(); m_thread = nullptr;
        m_report = {{"inspected", m_result->inspected}, {"removed", m_result->removed}, {"active", m_result->active},
            {"retained", m_result->retained}, {"complete", m_result->complete}, {"cancelled", m_result->cancelled}};
        m_message = !m_result->error.isEmpty() ? m_result->error : m_result->cancelled
            ? QStringLiteral("已取消，已回收的临时副本不会还原；剩余项可再次检查。")
            : m_result->retained ? QStringLiteral("扫描完成，部分目录归属不明确或无法安全删除，已保留。不会按文件名前缀清理旧版未登记文件。")
            : QStringLiteral("扫描完成。已跳过锁未释放的任务；作品原件和已保留候选不在此清理范围。");
        emit changed();
    });
    m_message = QStringLiteral("正在后台核对归属与任务锁，可取消。单次最多扫描 4096 项或 30 秒，需等待当前文件操作返回。");
    m_thread->start(); emit changed(); return true;
}
void MediaTemporaryCleanupController::cancel()
{
    if (!busy()) return;
    m_cancelled->store(true); m_message = QStringLiteral("正在停止清理，等待当前文件操作返回…"); emit changed();
}
}
