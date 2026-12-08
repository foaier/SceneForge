#include "videoproxycontroller.h"
#include "decodedmediaprobeclient.h"
#include "../project/projectcontroller.h"
#include <algorithm>

namespace sceneforge::media {
VideoProxyController::VideoProxyController(project::ProjectController* projects, QObject* parent, QString worker)
    : QObject(parent), m_projects(projects), m_worker(worker.isEmpty() ? defaultMediaProbeWorker() : std::move(worker))
{
    connect(projects, &project::ProjectController::draftChanged, this, &VideoProxyController::invalidate);
    connect(projects, &project::ProjectController::projectChanged, this, &VideoProxyController::invalidate);
    connect(projects, &project::ProjectController::episodeChanged, this, &VideoProxyController::invalidate);
}
VideoProxyController::~VideoProxyController()
{
    if (m_thread) { m_cancelled->store(true); m_thread->wait(); delete m_thread; m_projects->endAudioIo(); }
}
bool VideoProxyController::fail(const QString& message)
{
    m_status = "failed"; m_message = message; m_report.clear(); m_review = {}; m_cleanup = {}; emit changed(); return false;
}
QVariantList VideoProxyController::assets(const QVariantMap& baseline) const
{
    project::ProjectInfo info; project::ProjectDraft draft;
    if (!m_projects->captureEditSequence(baseline, &info, &draft, nullptr)) return {};
    QVariantList result;
    for (const auto& asset : draft.mediaAssets) if (asset.mediaType == "video")
        result.append(QVariantMap{{"id", asset.id}, {"label", asset.sourceName}});
    return result;
}
bool VideoProxyController::inspect(const QVariantMap& baseline, const QString& assetId, int streamIndex, int maximumDimension)
{
    if (busy()) return false;
    reset();
    project::ProjectInfo info; project::ProjectDraft draft; QString error;
    if (!m_projects->captureEditSequence(baseline, &info, &draft, &error)) return fail(error);
    const auto asset = std::find_if(draft.mediaAssets.cbegin(), draft.mediaAssets.cend(), [&](const auto& value) { return value.id == assetId && value.mediaType == "video"; });
    if (asset == draft.mediaAssets.cend()) return fail(QStringLiteral("所选视频已不存在，请重新读取作品。"));
    if (streamIndex < -1 || streamIndex > 255 || !QList<int>{320, 640, 1280, 1920}.contains(maximumDimension))
        return fail(QStringLiteral("视频流或代理长边设置无效。"));
    if (!m_projects->beginAudioIo()) return fail(m_projects->errorMessage());
    m_baseline = baseline; m_asset = *asset; m_invalidated = false; m_discarded = false;
    m_cancelled = std::make_shared<std::atomic_bool>(false); m_result = std::make_shared<Result>();
    m_thread = QThread::create([root = info.path, asset = *asset, worker = m_worker, streamIndex, maximumDimension,
        cancelled = m_cancelled, result = m_result] {
        try { result->success = inspectVideoProxy(root, asset, worker, streamIndex, maximumDimension, *cancelled, &result->review, &result->error); }
        catch (...) { result->error = QStringLiteral("代理方案检查异常，未生成或改动代理。 "); }
    });
    connect(m_thread, &QThread::finished, this, &VideoProxyController::finish);
    m_status = "checking"; m_message = QStringLiteral("正在核验原件、视频流和现有代理，可取消…");
    m_thread->start(); emit changed(); return true;
}
bool VideoProxyController::generate(bool confirmed) { return startWrite({}, confirmed); }
bool VideoProxyController::reconnect(const QUrl& file, bool confirmed)
{
    if (busy()) return false;
    if (!file.isLocalFile() || file.toLocalFile().isEmpty()) return fail(QStringLiteral("请选择本机已有的代理副本。"));
    return startWrite(file.toLocalFile(), confirmed);
}
bool VideoProxyController::startWrite(const QString& reconnectPath, bool confirmed)
{
    if (busy()) return false;
    if (!confirmed || m_status != "review" || m_report.isEmpty()) return fail(QStringLiteral("请先检查代理方案并明确确认操作。"));
    project::ProjectInfo info; project::ProjectDraft draft; QString error;
    if (!m_projects->captureEditSequence(m_baseline, &info, &draft, &error)) return fail(error);
    if (!reconnectPath.isEmpty() && m_review.state != "payload_missing") return fail(QStringLiteral("当前代理不能重连，请重新检查。"));
    if (!m_projects->beginAudioIo()) return fail(m_projects->errorMessage());
    m_cancelled = std::make_shared<std::atomic_bool>(false); m_result = std::make_shared<Result>();
    m_thread = QThread::create([root = info.path, asset = m_asset, worker = m_worker, review = m_review, reconnectPath,
        cancelled = m_cancelled, result = m_result] {
        try {
            result->review = review; VideoProxyRecord record;
            if (reconnectPath.isEmpty()) {
                result->success = generateReviewedVideoProxy(root, asset, worker, review, *cancelled, &record, &result->error);
                if (result->success) result->review.existing = record;
            } else result->success = reconnectReviewedVideoProxy(root, asset, worker, review, reconnectPath, *cancelled, &result->error);
            result->published = result->success;
            if (result->success) { result->review.state = "ready"; result->review.detail = QStringLiteral("代理已保存并核验对应关系；原件和剪辑内容保持不变。"); }
        } catch (...) { result->error = QStringLiteral("代理操作异常，请重新检查当前登记后重试。"); }
    });
    connect(m_thread, &QThread::finished, this, &VideoProxyController::finish);
    m_status = reconnectPath.isEmpty() ? "generating" : "reconnecting";
    m_message = reconnectPath.isEmpty() ? QStringLiteral("正在生成、完整复核并保存代理，可取消…") : QStringLiteral("正在核对并重连代理副本，可取消…");
    m_thread->start(); emit changed(); return true;
}
void VideoProxyController::cancel()
{
    if (!busy()) return;
    m_cancelled->store(true); m_message = QStringLiteral("正在取消代理任务…"); emit changed();
}
void VideoProxyController::reset()
{
    m_report.clear(); m_streams.clear(); m_review = {}; m_cleanup = {};
    if (busy()) { m_discarded = true; cancel(); }
    else { m_baseline.clear(); m_status = "idle"; m_message.clear(); }
    emit changed();
}
void VideoProxyController::invalidate()
{
    if (m_baseline.isEmpty() || m_invalidated) return;
    project::ProjectInfo info; project::ProjectDraft draft;
    if (m_projects->captureEditSequence(m_baseline, &info, &draft, nullptr)) return;
    m_invalidated = true; m_report.clear(); m_review = {}; m_cleanup = {}; m_streams.clear();
    if (busy()) cancel();
    else { m_status = "stale"; m_message = QStringLiteral("作品或版本已变化，请重新读取并检查代理方案。"); emit changed(); }
}
void VideoProxyController::finish()
{
    invalidate(); m_thread->deleteLater(); m_thread = nullptr; m_projects->endAudioIo();
    m_report.clear(); m_review = {}; m_cleanup = {}; m_streams.clear();
    if (m_discarded) { m_status = "idle"; m_message.clear(); m_baseline.clear(); }
    else if (m_invalidated) {
        m_status = "stale"; m_message = m_result->published
            ? QStringLiteral("代理已完成保存，但作品上下文随后变化，请重新检查。") : QStringLiteral("作品已变化，代理任务已取消，请重新读取。");
        if (m_result->cleanupWrite) m_message += QStringLiteral(" 已清理 %1 个旧文件，释放 %2 字节。")
            .arg(m_result->cleanupResult.removedFiles).arg(m_result->cleanupResult.removedBytes);
    } else if (m_result->cleanup && m_result->cleanupWrite) {
        const auto& result = m_result->cleanupResult;
        m_report = {{"removedBytes", result.removedBytes}, {"removedFiles", result.removedFiles}};
        m_status = m_result->success ? "cleanup_completed" : (m_cancelled->load() ? "cancelled" : "failed");
        m_message = QStringLiteral("已移除 %1 个旧代理文件／回执，释放 %2 字节。%3")
            .arg(result.removedFiles).arg(result.removedBytes)
            .arg(m_result->success ? QStringLiteral("原件与当前代理保持；可重新检查目录。") : m_result->error);
    } else if (m_result->cleanup && m_result->success && !m_cancelled->load()) {
        m_cleanup = m_result->cleanupPlan;
        m_report = {{"entries", int(m_cleanup.entries.size())}, {"bytes", m_cleanup.bytes}, {"retainedFiles", m_cleanup.retainedFiles}};
        m_status = "cleanup_review";
        m_message = QStringLiteral("可清理 %1 份旧代理／残留回执，释放 %2 字节；保留 %3 个其他目录项。")
            .arg(m_cleanup.entries.size()).arg(m_cleanup.bytes).arg(m_cleanup.retainedFiles);
    } else if (m_result->success && (!m_cancelled->load() || m_result->published)) {
        m_review = m_result->review; m_streams = m_review.streams; m_report = describeVideoProxyReview(m_asset, m_review);
        m_status = "review"; m_message = m_result->published ? QStringLiteral("代理操作完成。") : QStringLiteral("检查完成，请查看方案后确认操作。");
    } else if (m_cancelled->load()) { m_status = "cancelled"; m_message = QStringLiteral("代理任务已取消，未完成的结果未采用。"); }
    else { m_status = "failed"; m_message = m_result->error; }
    m_result.reset(); emit changed();
}
} // 命名空间 sceneforge::media
