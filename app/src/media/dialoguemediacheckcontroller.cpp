#include "dialoguemediacheckcontroller.h"
#include "dialoguemediacontext.h"
#include "../project/projectcontroller.h"
#include <QJsonObject>
#include <QDateTime>

namespace sceneforge::media {
DialogueMediaCheckController::DialogueMediaCheckController(project::ProjectController* projects, QObject* parent)
    : QObject(parent), m_projects(projects)
{
    m_timeout.setSingleShot(true); m_timeout.setInterval(60000);
    connect(&m_timeout, &QTimer::timeout, this, [this] { m_timedOut = true; cancel(); });
    connect(projects, &project::ProjectController::projectChanged, this, &DialogueMediaCheckController::contextChanged);
    connect(projects, &project::ProjectController::episodeChanged, this, &DialogueMediaCheckController::contextChanged);
    connect(projects, &project::ProjectController::draftChanged, this, &DialogueMediaCheckController::contextChanged);
}
DialogueMediaCheckController::~DialogueMediaCheckController()
{
    if (m_thread) { m_cancelled->store(true); m_thread->wait(); delete m_thread; m_projects->endAudioIo(); }
}
QVariantMap DialogueMediaCheckController::context(const QString& lineId, const QString& candidateId) const
{
    return dialogueMediaContext(*m_projects, lineId, candidateId);
}
bool DialogueMediaCheckController::start(const QString& lineId, const QString& candidateId, const QString& videoId,
    const QString& subtitleId, bool subtitleScopeConfirmed)
{
    if (busy()) return false;
    m_action.clear(); m_selectedCue.clear();
    m_report.clear(); m_comparison.clear(); m_baseline.clear();
    const auto baseline = context(lineId, candidateId);
    const auto fail = [&](const QString& error) { m_message = error; emit changed(); return false; };
    DialogueMediaCheckInput input; QString error;
    if (!prepareDialogueMediaCheck(baseline, videoId, subtitleId, subtitleScopeConfirmed, &input, &error)) return fail(error);
    if (!m_projects->beginAudioIo()) return fail(m_projects->errorMessage());
    // 检查独占当前作品的媒体 I/O；先停止正在进行的短片段试听。
    emit m_projects->audioPlaybackRequested(this);
    m_lineId = lineId; m_candidateId = candidateId; m_baseline = baseline; m_timedOut = false;
    m_cancelled = std::make_shared<std::atomic_bool>(false); m_result = std::make_shared<DialogueMediaCheckResult>();
    m_thread = QThread::create([input, cancelled = m_cancelled, result = m_result] {
        try { *result = checkDialogueMedia(input, *cancelled); }
        catch (...) { result->success = false; result->report.clear(); result->error = QStringLiteral("媒体检查异常中止，未采用不完整结果。"); }
    });
    connect(m_thread, &QThread::finished, this, &DialogueMediaCheckController::finish);
    m_message = QStringLiteral("正在核验原件、读取解码视频时间与字幕；可取消，60 秒后请求超时取消，需等待当前系统读取返回。");
    m_timeout.start(); m_thread->start(); emit changed(); return true;
}
void DialogueMediaCheckController::finish()
{
    m_timeout.stop(); m_thread->deleteLater(); m_thread = nullptr; m_projects->endAudioIo();
    if (m_cancelled->load()) m_message = m_timedOut ? QStringLiteral("媒体检查超时，未采用不完整结果。") : QStringLiteral("媒体检查已取消，原件及候选保持不变。");
    else if (QJsonObject::fromVariantMap(m_baseline) != QJsonObject::fromVariantMap(context(m_lineId, m_candidateId)))
        m_message = QStringLiteral("对白、录音、镜头或关联素材已变化，已丢弃旧检查结果。");
    else if (!m_result->success) m_message = m_result->error;
    else {
        m_report = m_result->report;
        m_message = QStringLiteral("本次时间范围读取完成。文件在检查前后通过摘要核验，外部修改后需重新检查。");
        if (!m_action.isEmpty()) {
            if (!m_selectedCue.isEmpty()) {
                m_comparison = compareDialogueSubtitle(m_report, m_selectedCue.value("index").toInt());
                auto actual = m_comparison.value("cue").toMap(); actual.remove("label");
                if (QJsonObject::fromVariantMap(actual) != QJsonObject::fromVariantMap(m_selectedCue)) {
                    m_report.clear(); m_comparison.clear(); m_message = QStringLiteral("字幕段与已确认快照不一致，请重新选择，未保存新关联。");
                    emit changed(); return;
                }
            }
            if (m_action == "save") {
                const QVariantMap link{{"input", m_baseline.value("savedSelection").toMap().value("currentInput")},
                    {"videoAssetId", m_report.value("videoAssetId")}, {"videoSha256", m_report.value("videoSha256")},
                    {"subtitleAssetId", m_report.value("subtitleAssetId")}, {"subtitleSha256", m_report.value("subtitleSha256")},
                    {"cue", m_selectedCue}, {"checkedAt", m_report.value("checkedAt")},
                    {"confirmedAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)}, {"reviewRequired", false}};
                if (m_projects->saveDialogueMediaLink(m_projects->dialogueAudioSnapshot(m_lineId), m_candidateId, link)) {
                    emit selectionSaved();
                    m_message = QStringLiteral("已重新核验原件并保存本句媒体关联；原录音、视频和字幕未修改。");
                } else m_message = m_projects->errorMessage();
            }
        }
    }
    emit changed();
}
bool DialogueMediaCheckController::saveSelection(bool explicitlyConfirmed)
{
    if (busy()) return false;
    contextChanged();
    if (!explicitlyConfirmed || m_report.isEmpty() || (!m_report.value("subtitleAssetId").toString().isEmpty() && m_comparison.isEmpty())) {
        m_message = QStringLiteral("请先检查视频、明确选择并对照字幕段，再确认保存关联。"); emit changed(); return false;
    }
    auto selected = m_comparison.value("cue").toMap(); selected.remove("label");
    const auto video = m_report.value("videoAssetId").toString(), subtitle = m_report.value("subtitleAssetId").toString();
    // 保存按钮重新读取原件，防止把上次只读检查后的外部文件变化写成已确认。
    if (!start(m_lineId, m_candidateId, video, subtitle, true)) return false;
    m_action = QStringLiteral("save"); m_selectedCue = selected; return true;
}
bool DialogueMediaCheckController::recheckSaved(const QString& lineId, const QString& candidateId)
{
    if (busy()) return false;
    const auto saved = m_projects->dialogueMediaLinkStatus(lineId, candidateId);
    if (saved.value("status") != "linked") {
        m_message = QStringLiteral("已保存关联缺失或需要重新确认，请明确选择文件与字幕段后检查。"); emit changed(); return false;
    }
    const auto link = saved.value("link").toMap();
    if (!start(lineId, candidateId, link.value("videoAssetId").toString(), link.value("subtitleAssetId").toString(), true)) return false;
    m_action = QStringLiteral("recheck"); m_selectedCue = link.value("cue").toMap(); return true;
}
bool DialogueMediaCheckController::removeSaved(const QString& lineId, const QString& candidateId,
    const QVariantMap& expectedLink, bool explicitlyConfirmed)
{
    if (busy() || !explicitlyConfirmed) return false;
    const auto current = m_projects->dialogueMediaLinkStatus(lineId, candidateId).value("link").toMap();
    if (expectedLink.isEmpty() || QJsonObject::fromVariantMap(current) != QJsonObject::fromVariantMap(expectedLink)) {
        m_message = QStringLiteral("保存的媒体关联已变化，请刷新后再移除。"); emit changed(); return false;
    }
    if (!m_projects->saveDialogueMediaLink(m_projects->dialogueAudioSnapshot(lineId), candidateId, {})) {
        m_message = m_projects->errorMessage(); emit changed(); return false;
    }
    emit selectionSaved(); m_message = QStringLiteral("已移除保存的媒体关联，原件仍可使用。"); emit changed(); return true;
}
bool DialogueMediaCheckController::compareSubtitle(int cueIndex, bool explicitlySelected)
{
    m_comparison.clear();
    if (busy() || !explicitlySelected || m_report.isEmpty()) { emit changed(); return false; }
    contextChanged();
    if (m_report.isEmpty()) return false;
    m_comparison = compareDialogueSubtitle(m_report, cueIndex); emit changed(); return !m_comparison.isEmpty();
}
void DialogueMediaCheckController::contextChanged()
{
    if (m_baseline.isEmpty() || QJsonObject::fromVariantMap(m_baseline) == QJsonObject::fromVariantMap(context(m_lineId, m_candidateId))) return;
    if (busy()) cancel();
    m_report.clear(); m_comparison.clear();
    m_message = QStringLiteral("对白、录音、镜头或关联素材已变化，请重新选择并检查。"); emit changed();
}
void DialogueMediaCheckController::cancel()
{
    if (m_thread) { m_cancelled->store(true); m_message = QStringLiteral("正在取消媒体检查，等待当前读取返回…"); emit changed(); }
}
void DialogueMediaCheckController::reset()
{
    cancel(); m_report.clear(); m_comparison.clear();
    if (!busy()) { m_baseline.clear(); m_message.clear(); }
    emit changed();
}
} // 命名空间 sceneforge::media
