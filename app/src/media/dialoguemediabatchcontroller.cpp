#include "dialoguemediabatchcontroller.h"
#include "../project/projectcontroller.h"
#include <QJsonObject>
#include <QSet>

namespace sceneforge::media {
DialogueMediaBatchController::DialogueMediaBatchController(project::ProjectController* projects, QObject* parent)
    : QObject(parent), m_projects(projects)
{
    m_timeout.setSingleShot(true); m_timeout.setInterval(60000);
    connect(&m_timeout, &QTimer::timeout, this, [this] { m_timedOut = true; cancel(); });
    connect(projects, &project::ProjectController::projectChanged, this, &DialogueMediaBatchController::contextChanged);
    connect(projects, &project::ProjectController::episodeChanged, this, &DialogueMediaBatchController::contextChanged);
    connect(projects, &project::ProjectController::draftChanged, this, &DialogueMediaBatchController::contextChanged);
    connect(this, &DialogueMediaBatchController::progressReady, this, [this](int index, const QVariantMap& row) {
        if (!busy() || m_invalidated || m_cancelled->load()) return;
        if (index >= 0 && index < m_rows.size()) m_rows[index] = row;
        m_message = index < 0 ? QStringLiteral("正在复核本批已读取的媒体原件…") : m_signalOnly
            ? QStringLiteral("正在按语言逐句测量源录音片段…") : QStringLiteral("正在按语言逐句读取实际画面与字幕时间…");
        m_timeout.start(); emit changed();
    }, Qt::QueuedConnection);
}
DialogueMediaBatchController::~DialogueMediaBatchController()
{
    if (m_thread) { m_cancelled->store(true); m_thread->wait(); delete m_thread; m_projects->endAudioIo(); }
}
QVariantMap DialogueMediaBatchController::summary() const
{
    int ready = 0, checked = 0, unavailable = 0, failed = 0, unchecked = 0, findings = 0;
    QSet<QString> lines;
    for (const auto& value : m_rows) {
        const auto row = value.toMap(); const auto state = row.value("state").toString();
        if (!row.value("lineId").toString().isEmpty() && row.value("lineAvailable", true).toBool()) lines.insert(row.value("lineId").toString());
        if (state == "pending" || state == "checking") ++ready;
        else if (state == "checked") { ++checked; findings += int(row.value("findings").toList().size()); }
        else if (state == "failed" || state == "source_changed") ++failed;
        else if (state == "cancelled" || state == "not_checked") ++unchecked;
        else ++unavailable;
    }
    return {{"language", m_language}, {"lineCount", int(lines.size())}, {"readyCount", ready}, {"checkedCount", checked},
        {"unavailableCount", unavailable}, {"failedCount", failed}, {"uncheckedCount", unchecked}, {"findingCount", findings},
        {"finished", m_finished}, {"cancelled", m_wasCancelled}, {"finalVerificationComplete", m_finalVerificationComplete},
        {"signalOnly", m_signalOnly}, {"formalSubtitles", m_formalSubtitles}, {"itemCount", int(m_rows.size())}};
}
bool DialogueMediaBatchController::prepare(const QString& language, bool signalOnly)
{ return preparePlan(language, signalOnly, false); }
bool DialogueMediaBatchController::prepareSubtitles(const QString& language)
{ return preparePlan(language, false, true); }
DialogueMediaBatchPlan DialogueMediaBatchController::currentPlan() const
{
    return m_formalSubtitles ? planFormalSubtitleBatch(*m_projects, m_language, m_videoByShot)
        : planDialogueMediaBatch(*m_projects, m_language, m_signalOnly);
}
void DialogueMediaBatchController::replaceRows()
{
    m_rows.clear();
    for (const auto& entry : m_plan.entries) m_rows.append(entry.row);
    m_prepared = !m_rows.isEmpty();
}
bool DialogueMediaBatchController::preparePlan(const QString& language, bool signalOnly, bool formalSubtitles)
{
    if (busy()) return false;
    reset(); m_language = language.trimmed(); m_signalOnly = signalOnly; m_formalSubtitles = formalSubtitles;
    if (m_language.isEmpty() || m_projects->currentProjectId().isEmpty()) {
        m_message = QStringLiteral("请打开作品并选择本集对白语言。"); emit changed(); return false;
    }
    m_plan = currentPlan();
    m_invalidated = false;
    replaceRows();
    m_message = !m_prepared ? QStringLiteral("本集没有所选语言的对白或字幕。") : m_formalSubtitles
        ? QStringLiteral("已列出本语言字幕段和缺少字幕的对白。请在条目详情中选择镜头视频，核对完整清单后再开始。") : m_signalOnly
        ? QStringLiteral("请核对逐句录音清单，再确认开始。缺少采用录音的句子保留；不要求画面或字幕。")
        : QStringLiteral("请核对下方逐句文件清单，再确认开始读取。缺少录音或关联需复核的句子会明确保留。");
    emit changed(); return m_prepared;
}
bool DialogueMediaBatchController::selectSubtitleVideo(const QString& rowId, const QString& videoId)
{
    if (busy()) return false;
    contextChanged();
    if (!m_prepared || !m_formalSubtitles) return false;
    QVariantMap selected;
    for (const auto& item : m_rows) if (item.toMap().value("rowId") == rowId) selected = item.toMap();
    bool allowed = videoId.isEmpty();
    for (const auto& item : selected.value("videoChoices").toList()) allowed = allowed || item.toMap().value("id") == videoId;
    if (!selected.value("canSelectVideo").toBool() || !allowed) {
        m_message = QStringLiteral("该字幕位置无法对照，或所选视频不属于该镜头，请重新核对。"); emit changed(); return false;
    }
    const auto shotId = selected.value("shotId").toString();
    if (videoId.isEmpty()) m_videoByShot.remove(shotId); else m_videoByShot.insert(shotId, videoId);
    m_plan = currentPlan(); replaceRows();
    m_message = QStringLiteral("已更新本语言同镜头字幕段的视频选择。请核对清单；这不会修改已保存的字幕或文件关联。");
    emit changed(); return true;
}
bool DialogueMediaBatchController::start(bool explicitlyConfirmed)
{
    if (busy()) return false;
    contextChanged();
    if (!explicitlyConfirmed || !m_prepared || summary().value("readyCount").toInt() == 0) {
        m_message = QStringLiteral("请先生成清单，核对至少一句具备检查条件的录音或媒体，再确认开始。"); emit changed(); return false;
    }
    if (!m_projects->beginAudioIo()) { m_message = m_projects->errorMessage(); emit changed(); return false; }
    emit m_projects->audioPlaybackRequested(this);
    m_prepared = false; m_invalidated = false; m_timedOut = false;
    m_cancelled = std::make_shared<std::atomic_bool>(false); m_result = std::make_shared<DialogueMediaBatchResult>();
    m_thread = QThread::create([this, entries = m_plan.entries, cancelled = m_cancelled, result = m_result] {
        try { *result = checkDialogueMediaBatch(entries, *cancelled, [this](int index, const QVariantMap& row) { emit progressReady(index, row); }); }
        catch (...) {
            result->rows.clear(); result->finalVerificationComplete = false;
            for (const auto& entry : entries) {
                auto row = entry.row;
                if (entry.ready) { row.insert("state", "failed"); row.insert("message", QStringLiteral("批次异常中止，结果未保留，请重新检查。")); }
                result->rows.append(row);
            }
        }
    });
    connect(m_thread, &QThread::finished, this, &DialogueMediaBatchController::finish);
    m_message = QStringLiteral("正在检查；单句或单个原件复核超过 60 秒将请求取消，需等待当前系统读取返回。");
    m_timeout.start(); m_thread->start(); emit changed(); return true;
}
void DialogueMediaBatchController::finish()
{
    m_timeout.stop();
    // 结束时再比较当前清单，包含未采用、缺失项，不能只核对已成功读取的句子。
    contextChanged();
    m_thread->deleteLater(); m_thread = nullptr; m_projects->endAudioIo();
    if (!m_invalidated) {
        m_rows = m_result->rows; m_finished = true; m_wasCancelled = m_cancelled->load();
        m_finalVerificationComplete = m_result->finalVerificationComplete && !m_wasCancelled;
        if (m_wasCancelled) {
            for (auto& value : m_rows) {
                auto row = value.toMap();
                if (row.value("state") == "checked") {
                    row.insert("sourcesVerified", false); row.insert("message", QStringLiteral("保留已读取的历史结果；批次取消，未完成结束原件复核。")); value = row;
                }
            }
        }
        m_message = m_wasCancelled ? (m_timedOut ? QStringLiteral("读取超时，批次已取消；请核对已读和未检查项目。") : QStringLiteral("已取消；保留已读取的历史结果，剩余项目未检查，结束复核未完成。"))
            : QStringLiteral("批次读取结束。请分别查看检查提示、读取失败及未具备条件的句子；这不代表整集声音验收通过。");
    }
    emit changed();
}
void DialogueMediaBatchController::contextChanged()
{
    if (m_plan.baseline.isEmpty() || m_invalidated) return;
    if (QJsonObject::fromVariantMap(m_plan.baseline) == QJsonObject::fromVariantMap(currentPlan().baseline)) return;
    reset(); m_message = QStringLiteral("作品、字幕、对白、录音或媒体登记已变化，旧清单和结果已清除，请重新生成清单。"); emit changed();
}
void DialogueMediaBatchController::cancel()
{
    if (!busy()) return;
    m_cancelled->store(true); m_timeout.stop();
    m_message = QStringLiteral("正在取消整集媒体检查，等待当前读取返回…"); emit changed();
}
void DialogueMediaBatchController::reset()
{
    cancel(); m_invalidated = true; m_prepared = false; m_plan = {}; m_rows.clear(); m_language.clear(); m_message.clear();
    m_signalOnly = false; m_formalSubtitles = false; m_videoByShot.clear();
    m_finalVerificationComplete = false; m_finished = false; m_wasCancelled = false; emit changed();
}
} // 命名空间 sceneforge::media
