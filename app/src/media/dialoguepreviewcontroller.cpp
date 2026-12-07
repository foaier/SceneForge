#include "dialoguepreviewcontroller.h"
#include "dialoguemediacontext.h"
#include "subtitlepreviewcontext.h"
#include "../project/projectcontroller.h"
#include <QJsonObject>

namespace sceneforge::media {
DialoguePreviewController::DialoguePreviewController(project::ProjectController* projects, QObject* parent)
    : QObject(parent), m_projects(projects)
{
    m_timeout.setSingleShot(true); m_timeout.setInterval(60000); m_refresh.setInterval(16);
    connect(&m_timeout, &QTimer::timeout, this, [this] { m_timedOut = true; cancel(); });
    connect(&m_refresh, &QTimer::timeout, this, [this] {
        if (m_invalidated || !busy() || m_cancelled->load()) return;
        const auto frame = m_frames->state();
        if (frame.revision != m_frame.revision) { m_frame = frame; emit frameChanged(); }
    });
    connect(this, &DialoguePreviewController::phaseRequested, this, [this](const QString& phase) {
        if (!busy() || m_invalidated || m_cancelled->load()) return;
        m_status = phase;
        if (phase == "playing") { m_timeout.stop(); m_message = QStringLiteral("正在播放所选录音和对应画面；视频原声不混入。可停止后调整片段与位置，再确认关联并重播。"); }
        else {
            m_timeout.start();
            m_message = phase == "verifying" ? QStringLiteral("播放已结束，正在复核原件…") : QStringLiteral("正在核验媒体并准备画面预览，可取消…");
        }
        emit changed();
    }, Qt::QueuedConnection);
    connect(projects, &project::ProjectController::projectChanged, this, &DialoguePreviewController::contextChanged);
    connect(projects, &project::ProjectController::episodeChanged, this, &DialoguePreviewController::contextChanged);
    connect(projects, &project::ProjectController::draftChanged, this, &DialoguePreviewController::contextChanged);
}
DialoguePreviewController::~DialoguePreviewController()
{
    if (m_thread) { m_cancelled->store(true); m_thread->wait(); delete m_thread; m_projects->endAudioIo(); }
}
QVariantMap DialoguePreviewController::context(const QString& lineId, const QString& candidateId) const
{ return dialogueMediaContext(*m_projects, lineId, candidateId); }
QVariantMap DialoguePreviewController::subtitleContext(const QString& trackId, const QString& segmentId) const
{ return subtitlePreviewContext(*m_projects, trackId, segmentId); }
bool DialoguePreviewController::fail(const QString& error)
{ m_status = "failed"; m_message = error; emit changed(); return false; }
QVariantMap DialoguePreviewController::currentContext() const
{
    const auto formal = m_baseline.value("formalSubtitle").toMap();
    return formal.isEmpty() ? context(m_lineId, m_candidateId)
        : subtitleContext(formal.value("trackId").toString(), formal.value("cue").toMap().value("id").toString());
}
bool DialoguePreviewController::startSubtitle(const QVariantMap& baseline, const QString& videoId, bool explicitlyConfirmed)
{
    if (busy()) return false;
    reset();
    const auto formal = baseline.value("formalSubtitle").toMap();
    const auto current = subtitleContext(formal.value("trackId").toString(), formal.value("cue").toMap().value("id").toString());
    if (!explicitlyConfirmed || current.isEmpty() || QJsonObject::fromVariantMap(current) != QJsonObject::fromVariantMap(baseline))
        return fail(QStringLiteral("字幕、录音或画面范围已变化，或尚未明确确认，请重新打开字幕预览。"));
    if (!current.value("subtitleError").toString().isEmpty()) return fail(current.value("subtitleError").toString());
    DialogueMediaCheckInput input; QString error;
    if (!prepareDialogueMediaCheck(current, videoId, {}, false, &input, &error)) return fail(error);
    return launch(input, {}, current);
}
bool DialoguePreviewController::start(const QString& lineId, const QString& candidateId, bool explicitlyConfirmed)
{
    if (busy()) return false;
    reset();
    const auto baseline = context(lineId, candidateId), saved = baseline.value("savedSelection").toMap();
    if (!explicitlyConfirmed || saved.value("status") != "linked")
        return fail(QStringLiteral("请先检查并明确保存本句画面／字幕关联，再确认共同预览。"));
    const auto link = saved.value("link").toMap(); DialogueMediaCheckInput input; QString error;
    if (!prepareDialogueMediaCheck(baseline, link.value("videoAssetId").toString(), link.value("subtitleAssetId").toString(), true, &input, &error)) return fail(error);
    return launch(input, link.value("cue").toMap(), baseline);
}
bool DialoguePreviewController::launch(const DialogueMediaCheckInput& input, const QVariantMap& cue, const QVariantMap& baseline)
{
    if (!m_projects->beginAudioIo()) return fail(m_projects->errorMessage());
    emit m_projects->audioPlaybackRequested(this);
    m_lineId = baseline.value("line").toMap().value("id").toString(); m_candidateId = input.audio.id;
    m_baseline = baseline; m_invalidated = false; m_timedOut = false;
    m_cancelled = std::make_shared<std::atomic_bool>(false); m_result = std::make_shared<DialoguePreviewResult>();
    m_thread = QThread::create([this, input, cue, formal = baseline.value("formalSubtitle").toMap(), cancelled = m_cancelled, result = m_result, frames = m_frames] {
        try { *result = playDialoguePreview(input, cue, *cancelled, frames.get(), [this](const QString& phase) { emit phaseRequested(phase); }, formal); }
        catch (...) { result->success = false; result->error = QStringLiteral("音画预览异常中止，原件与关联保持不变。"); frames->clear(); }
    });
    connect(m_thread, &QThread::finished, this, &DialoguePreviewController::finish);
    m_status = "preparing"; m_message = QStringLiteral("正在准备所选录音和画面，60 秒无准备进度将请求取消，需等待系统读取返回。");
    m_timeout.start(); m_refresh.start(); m_thread->start(); emit changed(); return true;
}
void DialoguePreviewController::finish()
{
    m_timeout.stop(); m_refresh.stop(); contextChanged();
    m_thread->deleteLater(); m_thread = nullptr; m_projects->endAudioIo();
    if (m_invalidated) clearFrame();
    else if (m_cancelled->load()) {
        clearFrame(); m_status = m_timedOut ? "failed" : "cancelled";
        m_message = m_timedOut ? QStringLiteral("准备或原件复核超时，已停止预览。") : QStringLiteral("预览已停止，未记为完整播放，原件与关联保持不变。");
    } else if (!m_result->success) { clearFrame(); m_status = "failed"; m_message = m_result->error; }
    else {
        m_frame = m_frames->state(); emit frameChanged(); m_report = m_result->report; m_status = "completed";
        m_message = QStringLiteral("录音与画面预览已播放至结束，并完成原件复核。画面为缩略预览；口型准确性、听感和实际设备延迟需人工判断。") + m_report.value("playbackWarning").toString();
    }
    emit changed();
}
void DialoguePreviewController::contextChanged()
{
    if (m_baseline.isEmpty() || m_invalidated
        || QJsonObject::fromVariantMap(m_baseline) == QJsonObject::fromVariantMap(currentContext())) return;
    reset(); m_status = "stale"; m_message = QStringLiteral("字幕、对白、录音或关联媒体已变化，旧预览已清除，请重新确认范围。"); emit changed();
}
void DialoguePreviewController::clearFrame()
{ m_frames->clear(); m_frame = m_frames->state(); emit frameChanged(); }
void DialoguePreviewController::cancel()
{
    if (!busy()) return;
    m_cancelled->store(true); m_timeout.stop(); m_message = QStringLiteral("正在停止音画预览，等待当前设备／读取返回…"); emit changed();
}
void DialoguePreviewController::reset()
{
    cancel(); m_invalidated = true; m_baseline.clear(); m_report.clear(); m_status = "idle"; m_message.clear(); clearFrame(); emit changed();
}
}
