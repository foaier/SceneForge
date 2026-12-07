#include "sequencesourcecontroller.h"
#include "decodedmediaprobeclient.h"
#include "verifiedmediasnapshot.h"
#include "sequencevideocolor.h"
#include "../project/projectcontroller.h"
#include <QCoreApplication>
#include <QDir>
#include <QUuid>
#include <algorithm>
#include <cmath>

namespace sceneforge::media {
namespace {
const project::EditSequenceDraft* find(const project::ProjectDraft& draft, const QVariantMap& baseline)
{
    const auto version = baseline.value("sequence").toMap().value("versionId").toString();
    for (const auto& sequence : draft.editSequences) if (sequence.versionId == version) return &sequence;
    return nullptr;
}
}
SequenceSourceController::SequenceSourceController(project::ProjectController* projects, QObject* parent, QString workerPath)
    : QObject(parent), m_projects(projects), m_worker(workerPath.isEmpty()
        ? QDir(QCoreApplication::applicationDirPath()).filePath("media-probe/SceneForgeMediaProbeWorker.exe") : std::move(workerPath))
{
    connect(projects, &project::ProjectController::draftChanged, this, &SequenceSourceController::invalidate);
    connect(projects, &project::ProjectController::projectChanged, this, &SequenceSourceController::invalidate);
    connect(projects, &project::ProjectController::episodeChanged, this, &SequenceSourceController::invalidate);
}
SequenceSourceController::~SequenceSourceController()
{
    if (m_thread) { m_cancelled->store(true); m_thread->wait(); delete m_thread; m_projects->endAudioIo(); }
}
QVariantList SequenceSourceController::choices(const QVariantMap& baseline, const QString& type) const
{
    project::ProjectInfo info; project::ProjectDraft draft;
    if (!m_projects->captureEditSequence(baseline, &info, &draft, nullptr)) return {};
    const auto* sequence = find(draft, baseline); if (!sequence) return {};
    QVariantList result;
    for (const auto& choice : project::sequenceSourceChoices(draft, *sequence, type))
        result.append(QVariantMap{{"key", choice.key}, {"label", choice.label}, {"rightsStatus", choice.asset.rightsStatus}});
    return result;
}
bool SequenceSourceController::add(const QVariantMap& baseline, const QString& trackId, const QString& choiceKey, int streamIndex, double start)
{
    if (busy()) return false;
    const auto fail = [&](const QString& message) { m_status = "failed"; m_message = message; emit changed(); return false; };
    if (!std::isfinite(start) || start < 0 || start > 86400LL * 48000 || std::floor(start) != start || streamIndex < 0 || streamIndex > 255)
        return fail(QStringLiteral("片段位置须为非负整数，媒体流序号须为 0–255。"));
    project::ProjectInfo info; project::ProjectDraft draft; QString error;
    if (!m_projects->captureEditSequence(baseline, &info, &draft, &error)) return fail(error);
    const auto* sequence = find(draft, baseline); if (!sequence) return fail(QStringLiteral("请先选择剪辑版本。"));
    QString type;
    for (const auto& track : sequence->videoTracks) if (track.id == trackId) type = "video";
    for (const auto& track : sequence->audioTracks) if (track.id == trackId) type = "audio";
    const auto available = project::sequenceSourceChoices(draft, *sequence, type);
    const auto selected = std::find_if(available.cbegin(), available.cend(), [&](const auto& c) { return c.key == choiceKey; });
    if (type.isEmpty() || selected == available.cend()) return fail(QStringLiteral("轨道或所选素材已不存在，请重新选择。"));
    if (!m_projects->beginAudioIo()) return fail(m_projects->errorMessage());
    m_baseline = baseline; m_choice = *selected; m_trackId = trackId; m_start = qint64(start); m_invalidated = false;
    m_cancelled = std::make_shared<std::atomic_bool>(false); m_result = std::make_shared<Result>();
    m_thread = QThread::create([root = info.path, choice = m_choice, type, rate = sequence->frameRate, streamIndex,
        worker = m_worker, cancelled = m_cancelled, result = m_result] {
        try {
            VerifiedMediaSnapshot source;
            if (!source.prepare(root, choice.asset, 2LL * 1024 * 1024 * 1024, *cancelled, &result->error)) return;
            if (!probeMediaInWorker(worker, {source.path(), choice.asset.sha256, choice.asset.fileSize, streamIndex}, *cancelled, &result->probe, &result->error)) return;
            const auto& probe = result->probe;
            if (probe.mediaType != type) { result->error = QStringLiteral("所选媒体流不是目标轨道的类型，请检查画面/声音流序号。"); return; }
            if (type == "video") {
                SequenceDisplayInput display;
                if (!sequenceVideoDisplayInput(probe, &display, &result->error)) return;
                if (probe.frameRate != rate) { result->error = QStringLiteral("实际视频帧率与剪辑不一致，请使用相同帧率的来源或另建剪辑。不会自动改速。"); return; }
            } else if (!probe.continuous || !probe.timestampsKnown || !probe.endKnown || probe.sampleRate > 96000 || probe.channels > 2) {
                result->error = QStringLiteral("当前声音剪辑需要连续时间、8–96 kHz 单/双声道来源。"); return;
            }
            if (choice.sourceOut > probe.sampleCount && type == "audio") { result->error = QStringLiteral("候选范围超出实际解码采样数，请先复核录音。"); return; }
            result->success = source.verifyOriginal(*cancelled, &result->error) && !cancelled->load();
        } catch (...) { result->error = QStringLiteral("实际素材探测异常，未向剪辑添加片段。"); }
    });
    connect(m_thread, &QThread::finished, this, &SequenceSourceController::finish);
    m_status = "preparing"; m_message = QStringLiteral("正在核验原件和实际媒体范围，可取消；完成后添加到所选轨道。");
    m_thread->start(); emit changed(); return true;
}
void SequenceSourceController::invalidate()
{
    if (!busy() || m_invalidated) return;
    project::ProjectInfo info; project::ProjectDraft draft;
    if (!m_projects->captureEditSequence(m_baseline, &info, &draft, nullptr)) { m_invalidated = true; cancel(); }
}
void SequenceSourceController::cancel()
{
    if (!busy()) return;
    m_cancelled->store(true); m_message = QStringLiteral("正在取消素材添加，等待当前读取结束…"); emit changed();
}
void SequenceSourceController::finish()
{
    invalidate(); m_thread->deleteLater(); m_thread = nullptr; m_projects->endAudioIo();
    if (m_invalidated) { m_status = "stale"; m_message = QStringLiteral("作品或剪辑已变化，旧素材探测结果未写入。请重新选择。" ); }
    else if (m_cancelled->load()) { m_status = "cancelled"; m_message = QStringLiteral("已取消添加，原素材与剪辑保持不变。" ); }
    else if (!m_result->success) { m_status = "failed"; m_message = m_result->error; }
    else {
        const auto& probe = m_result->probe; bool saved = false;
        const project::SequenceSource source{m_choice.asset.id, probe.sha256, probe.revisionId, probe.streamIndex};
        const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        if (probe.mediaType == "video") {
            project::SequenceVideoClip clip{id, m_choice.shotId, source, probe.frameRate, probe.frameCount, 0, probe.frameCount, m_start};
            saved = m_projects->appendEditSequenceClip(m_baseline, m_trackId, clip);
        } else {
            project::SequenceAudioClip clip; clip.id = id; clip.source = source;
            clip.dialogueId = m_choice.dialogueId; clip.soundCueId = m_choice.soundCueId; clip.candidateId = m_choice.candidateId;
            clip.sourceSampleRate = probe.sampleRate; clip.sourceSampleCount = probe.sampleCount;
            clip.sourceIn = m_choice.sourceIn; clip.sourceOut = m_choice.sourceOut < 0 ? probe.sampleCount : m_choice.sourceOut; clip.startSample = m_start;
            saved = m_projects->appendEditSequenceClip(m_baseline, m_trackId, clip);
        }
        m_status = saved ? "completed" : "failed";
        m_message = saved ? QStringLiteral("片段已添加并保存，可继续调整入出点和位置。新声音片段使用独立的 0 dB 增益。") : m_projects->errorMessage();
    }
    m_baseline.clear(); emit changed();
}
} // 命名空间 sceneforge::media
