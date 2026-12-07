#include "audiosignalcheckcontroller.h"
#include "dialoguecandidate.h"
#include "../project/projectcontroller.h"
#include <QJsonObject>

namespace sceneforge::media {
namespace {
bool same(const QVariantMap& a, const QVariantMap& b) { return QJsonObject::fromVariantMap(a) == QJsonObject::fromVariantMap(b); }
}
AudioSignalCheckController::AudioSignalCheckController(project::ProjectController* projects, QObject* parent)
    : QObject(parent), m_projects(projects)
{
    m_timeout.setSingleShot(true); m_timeout.setInterval(60000);
    connect(&m_timeout, &QTimer::timeout, this, [this] { m_timedOut = true; cancel(); });
    connect(projects, &project::ProjectController::projectChanged, this, &AudioSignalCheckController::contextChanged);
    connect(projects, &project::ProjectController::episodeChanged, this, &AudioSignalCheckController::contextChanged);
    connect(projects, &project::ProjectController::draftChanged, this, &AudioSignalCheckController::contextChanged);
}
AudioSignalCheckController::~AudioSignalCheckController()
{
    if (m_thread) { m_cancelled->store(true); m_thread->wait(); delete m_thread; m_projects->endAudioIo(); }
}
QVariantMap AudioSignalCheckController::context() const
{
    if (m_ownerId.isEmpty() || m_candidateId.isEmpty() || !QStringList{"dialogue", "sound"}.contains(m_kind)) return {};
    const auto snapshot = m_kind == "dialogue" ? m_projects->dialogueAudioSnapshot(m_ownerId) : m_projects->soundCueSnapshot(m_ownerId);
    for (const auto& value : snapshot.value("candidates").toList()) if (value.toMap().value("id") == m_candidateId)
        return {{"projectId", m_projects->currentProjectId()}, {"episodeId", m_projects->currentEpisodeId()},
            {"root", m_projects->currentProjectPath()}, {"snapshot", snapshot}, {"candidate", value}};
    return {};
}
bool AudioSignalCheckController::prepare(const QString& kind, const QString& ownerId, const QString& candidateId)
{
    if (busy()) return false;
    reset(); m_kind = kind; m_ownerId = ownerId; m_candidateId = candidateId;
    m_baseline = context(); m_invalidated = false;
    m_message = m_baseline.isEmpty() ? QStringLiteral("声音条目或候选不存在，请刷新后重选。")
        : QStringLiteral("检查此候选已保存的源片段，完成后显示各声道测量值；不应用混音增益或自动修改录音。");
    emit changed(); return !m_baseline.isEmpty();
}
bool AudioSignalCheckController::start()
{
    if (busy()) return false;
    contextChanged(); m_report.clear(); m_progress = 0;
    const auto fail = [&](const QString& message) { m_message = message; emit changed(); return false; };
    if (m_baseline.isEmpty() || m_invalidated) return fail(QStringLiteral("候选或片段已变化，请关闭并重新打开检查。"));
    const auto candidate = selection();
    project::AudioClipDraft clip; QString error;
    if (m_kind == "dialogue") {
        project::DialogueAudioDraft dialogue;
        if (!decodeDialogueCandidate(candidate, &dialogue, &error)) return fail(error);
        clip = dialogue;
    } else {
        auto raw = candidate;
        for (const auto& key : {"asset", "fileMissing", "stale", "clipStartSeconds", "clipEndSeconds", "directionSnapshot"}) raw.remove(key);
        if (!project::decodeAudioClip(raw, &clip, &error)) return fail(error);
    }
    if (!m_projects->beginAudioIo()) return fail(m_projects->errorMessage());
    emit m_projects->audioPlaybackRequested(this);
    m_cancelled = std::make_shared<std::atomic_bool>(false); m_result = std::make_shared<SignalAnalysisResult>(); m_timedOut = false;
    m_thread = QThread::create([this, root = m_baseline.value("root").toString(), asset = candidate.value("asset").toMap(), clip,
                               cancelled = m_cancelled, result = m_result] {
        try {
            *result = checkAudioSignal(root, asset, clip, *cancelled, [this, cancelled](int percent) {
                QMetaObject::invokeMethod(this, [this, cancelled, percent] {
                    if (!m_thread || m_cancelled != cancelled || cancelled->load() || m_invalidated) return;
                    m_progress = percent; m_message = percent < 100 ? QStringLiteral("正在分块测量已保存声音片段…") : QStringLiteral("测量完成，正在复核原件…"); emit changed();
                }, Qt::QueuedConnection);
            });
        } catch (...) { result->success = false; result->report.clear(); result->error = QStringLiteral("声音检查异常中止，没有完整结果。"); }
    });
    connect(m_thread, &QThread::finished, this, &AudioSignalCheckController::finish);
    m_message = QStringLiteral("正在校验声音原件并准备解码副本，可取消；超过 60 秒将请求停止。");
    m_timeout.start(); m_thread->start(); emit changed(); return true;
}
void AudioSignalCheckController::finish()
{
    m_timeout.stop(); m_thread->deleteLater(); m_thread = nullptr; m_projects->endAudioIo();
    if (m_invalidated || !same(context(), m_baseline)) m_message = QStringLiteral("作品、声音或片段已变化，旧测量结果已丢弃，请重新选择。");
    else if (m_cancelled->load()) m_message = m_timedOut ? QStringLiteral("声音检查超时，没有完整结果。") : QStringLiteral("声音检查已取消，没有完整结果。");
    else if (!m_result->success) m_message = m_result->error;
    else { m_report = m_result->report; m_progress = 100; m_message = QStringLiteral("测量及原件复核完成。提示供试听定位；没有提示也不代表对白清晰度或音质已验收。"); }
    emit changed();
}
void AudioSignalCheckController::contextChanged()
{
    if (m_baseline.isEmpty() || same(context(), m_baseline)) return;
    m_invalidated = true; cancel(); m_report.clear();
    m_message = QStringLiteral("候选、片段或作品内容已变化，请重新打开检查。"); emit changed();
}
void AudioSignalCheckController::cancel()
{
    if (!busy()) return;
    m_cancelled->store(true); m_timeout.stop(); m_message = QStringLiteral("正在停止声音检查，等待当前读取返回…"); emit changed();
}
void AudioSignalCheckController::reset()
{
    cancel(); m_invalidated = true; m_baseline.clear(); m_report.clear(); m_progress = 0;
    if (!busy()) m_message.clear();
    emit changed();
}
}
