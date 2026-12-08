#include "sequencemotioncontroller.h"
#include "sequencepicture.h"
#include "../project/projectcontroller.h"
#include "../project/sequencemotionbinding.h"
#include "../project/sequencemotioninputplan.h"
#include "../project/sequencevideoeffectcodec.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace sceneforge::media {
namespace {
double number(const QVariantMap& values, const char* name, double minimum, double maximum, bool integral = false)
{
    const auto value = values.value(QLatin1String(name)); bool ok = false; const auto n = value.toDouble(&ok);
    if (!ok || value.metaType().id() == QMetaType::Bool || !std::isfinite(n) || n < minimum || n > maximum || (integral && std::floor(n) != n))
        throw std::invalid_argument("分析帧范围、尺寸或跟踪区域无效。");
    return n;
}
const project::EditSequenceDraft* find(const project::ProjectDraft& draft, const QString& version)
{ for (const auto& sequence : draft.editSequences) if (sequence.versionId == version) return &sequence; return nullptr; }
QVariantMap describe(const project::SequenceMotionTrack& track)
{
    const auto& observations = track.result.observations; const auto& last = observations.last();
    QVariantList path;
    for (const auto& sample : observations) if (sample.located) {
        const auto& m = sample.transform;
        const auto center = track.settings.kind == FrameMotionKind::region ? sample.region.center()
            : QPointF(m[0]*.5+m[1]*.5+m[2],m[3]*.5+m[4]*.5+m[5]);
        path.append(QVariantMap{{"x",center.x()},{"y",center.y()}});
    }
    return {{"firstFrame",track.firstFrame},{"endFrame",track.endFrame},{"locatedEndFrame",last.sourceFrame+(last.located ? 1 : 0)},
        {"complete",track.result.complete},{"locatedFrames",observations.size()-(last.located ? 0 : 1)},
        {"algorithm",track.result.algorithm},{"reason",last.reason},{"width",track.analysisSize.width()},{"height",track.analysisSize.height()},{"path",path}};
}
QVariantMap observe(const project::SequenceMotionTrack& track, double frame)
{
    if (!std::isfinite(frame) || std::floor(frame) != frame || frame < track.firstFrame || frame >= track.firstFrame+track.result.observations.size()) return {};
    const auto& sample = track.result.observations[qsizetype(frame-track.firstFrame)];
    QVariantList transform; for (const double value : sample.transform) transform.append(value);
    return {{"frame",sample.sourceFrame},{"located",sample.located},{"x",sample.region.x()},{"y",sample.region.y()},
        {"width",sample.region.width()},{"height",sample.region.height()},{"transform",transform},
        {"evidencePoints",sample.evidencePoints},{"confidence",sample.confidence},{"reason",sample.reason}};
}
}
SequenceMotionController::SequenceMotionController(project::ProjectController* projects, QObject* parent, SequenceMotionWorkers workers)
    : QObject(parent), m_projects(projects), m_workers(std::move(workers))
{
    const QDir root(QCoreApplication::applicationDirPath());
    if (m_workers.probe.isEmpty()) m_workers.probe = root.filePath("media-probe/SceneForgeMediaProbeWorker.exe");
    if (m_workers.motion.isEmpty()) m_workers.motion = root.filePath("sequence-motion/SceneForgeMotionWorker.exe");
    m_timeout.setSingleShot(true); connect(&m_timeout,&QTimer::timeout,this,[this] { m_timedOut = true; cancel(); });
    connect(projects,&project::ProjectController::draftChanged,this,&SequenceMotionController::contextChanged);
    connect(projects,&project::ProjectController::projectChanged,this,&SequenceMotionController::contextChanged);
    connect(projects,&project::ProjectController::episodeChanged,this,&SequenceMotionController::contextChanged);
}
SequenceMotionController::~SequenceMotionController()
{ if (m_thread) { m_cancelled->store(true); m_thread->wait(); delete m_thread; m_projects->endAudioIo(); } }
bool SequenceMotionController::select(const QVariantMap& baseline, const QString& clipId, const QString& effectId,
    const QVariantList& values, const QVariantMap& options)
{
    const auto fail = [&](const QString& text) { clear(); m_status = "failed"; m_message = text; emit changed(); return false; };
    project::ProjectInfo info; project::ProjectDraft draft; QString error;
    if (!m_projects->captureEditSequence(baseline,&info,&draft,&error)) return fail(error);
    const auto* sequence = find(draft,baseline["sequence"].toMap()["versionId"].toString());
    if (!sequence) return fail(QStringLiteral("剪辑版本已不存在。"));
    try {
        const auto effects = project::readSequenceVideoEffects(QJsonValue::fromVariant(values));
        const auto selected = std::find_if(effects.cbegin(),effects.cend(),[&](const auto& effect) { return effect.id == effectId; });
        if (selected == effects.cend() || (selected->kind != "stabilize" && selected->kind != "trackedMask")) return fail(QStringLiteral("请选择画面稳定或运动跟踪遮罩。"));
        if (options.keys() != QStringList{"endFrame","firstFrame","height","maximumDimension","width","x","y"}) return fail(QStringLiteral("分析设置不完整。"));
        project::SequenceMotionTrack track;
        track.firstFrame = qint64(number(options,"firstFrame",0,86400LL*240,true)); track.endFrame = qint64(number(options,"endFrame",0,86400LL*240,true));
        const int maximumDimension = int(number(options,"maximumDimension",320,1280,true));
        if (maximumDimension != 320 && maximumDimension != 640 && maximumDimension != 1280) return fail(QStringLiteral("分析长边请选择 320、640 或 1280。"));
        const QRectF region(number(options,"x",0,1),number(options,"y",0,1),number(options,"width",0,1),number(options,"height",0,1));
        if (selected->kind == "trackedMask" && (region.isEmpty() || region.right() > 1 || region.bottom() > 1)) return fail(QStringLiteral("请在画面内指定非空跟踪区域。"));
        track.settings = selected->kind == "stabilize" ? FrameMotionSettings{FrameMotionKind::camera,{}} : FrameMotionSettings{FrameMotionKind::region,region};
        project::EditSequenceDraft input;
        if (!project::makeSequenceMotionInput(*sequence,clipId,effectId,effects,track.firstFrame,track.endFrame,&input,&error)) return fail(error);
        track.analysisSize = scaledSequenceDisplaySize({input.width,input.height},maximumDimension);
        track.inputDigest = project::sequenceMotionInputDigest(*sequence,clipId,effectId,effects);
        const QJsonObject identity{{"baseline",QJsonObject::fromVariantMap(baseline)},{"clipId",clipId},{"effectId",effectId},
            {"options",QJsonObject::fromVariantMap(options)},{"kind",selected->kind},{"inputDigest",track.inputDigest}};
        const auto key = QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(identity).toJson(QJsonDocument::Compact),QCryptographicHash::Sha256).toHex());
        if (key == m_key) return true;
        cancel(); m_key = key; m_clipId = clipId; m_effectId = effectId; m_baseline = baseline; m_input = std::move(input);
        m_track = std::move(track); m_maximumDimension = maximumDimension; m_compatibility.clear(); m_status = "selected";
        m_message = QStringLiteral("分析只产生候选；检查轨迹并采用后，仍须确认保存效果。"); emit changed(); return true;
    } catch (const std::exception& failure) { return fail(QString::fromUtf8(failure.what())); }
}
QVariantMap SequenceMotionController::summary() const
{
    if (m_status != "ready" && m_status != "partial") return {};
    return describe(m_track);
}
QVariantMap SequenceMotionController::observation(const QString& key, double frame) const
{
    if (busy() || key != m_key || (m_status != "ready" && m_status != "partial") || !std::isfinite(frame) || std::floor(frame) != frame
        || frame < m_track.firstFrame || frame >= m_track.firstFrame+m_track.result.observations.size()) return {};
    return observe(m_track,frame);
}
QVariantMap SequenceMotionController::inspectStored(const QVariantMap& baseline, const QString& clipId, const QString& effectId,
    const QVariantList& values, double frame) const
{
    const auto fail = [](const QString& error) { return QVariantMap{{"valid",false},{"error",error}}; };
    project::ProjectInfo info; project::ProjectDraft draft; QString error;
    if (!m_projects->captureEditSequence(baseline,&info,&draft,&error)) return fail(error);
    const auto* sequence = find(draft,baseline["sequence"].toMap()["versionId"].toString());
    if (!sequence) return fail(QStringLiteral("剪辑版本已不存在。"));
    try {
        const auto effects = project::readSequenceVideoEffects(QJsonValue::fromVariant(values));
        qint64 sourceFrames = 0;
        for (const auto& track : sequence->videoTracks) for (const auto& clip : track.clips) if (clip.id == clipId) sourceFrames = clip.sourceFrameCount;
        if (!project::validateSequenceVideoEffects(effects,sourceFrames,&error)) return fail(error);
        for (const auto& effect : effects) if (effect.id == effectId) {
            if (!effect.motion) return fail(QStringLiteral("尚无已采用轨迹；请先分析并检查候选。"));
            if (effect.motion->inputDigest != project::sequenceMotionInputDigest(*sequence,clipId,effectId,effects))
                return fail(QStringLiteral("已采用轨迹失效：原件、画幅或前置效果改变，请重新分析或关闭此效果。"));
            const auto details = describe(*effect.motion);
            if (effect.firstFrame < effect.motion->firstFrame || effect.endFrame > details["locatedEndFrame"].toLongLong())
                return fail(QStringLiteral("效果作用范围包含未定位的帧，请缩小范围或重新分析。"));
            return {{"valid",true},{"summary",details},{"observation",observe(*effect.motion,frame)}};
        }
        return fail(QStringLiteral("所选运动效果已不存在。"));
    } catch (const std::exception& failure) { return fail(QString::fromUtf8(failure.what())); }
}
QVariantMap SequenceMotionController::adopt(const QString& key, const QVariantList& currentEffects, bool acceptPartial, bool resetSeedMask) const
{
    const auto fail = [](const QString& text) { return QVariantMap{{"ready",false},{"error",text}}; };
    if (busy() || key != m_key || (m_status != "ready" && m_status != "partial")) return fail(QStringLiteral("当前分析尚未就绪或已失效。"));
    if (!m_track.result.complete && !acceptPartial) return fail(QStringLiteral("跟踪已丢失；请明确选择只采用成功范围，或重新指定区域分析。"));
    project::ProjectInfo info; project::ProjectDraft draft; QString error;
    if (!m_projects->captureEditSequence(m_baseline,&info,&draft,&error)) return fail(error);
    const auto* sequence = find(draft,m_input.versionId); if (!sequence) return fail(QStringLiteral("原剪辑版本已不存在。"));
    try {
        auto effects = project::readSequenceVideoEffects(QJsonValue::fromVariant(currentEffects));
        if (project::sequenceMotionInputDigest(*sequence,m_clipId,m_effectId,effects) != m_track.inputDigest) return fail(QStringLiteral("分析依据已改变，请重新分析。"));
        const auto selected = std::find_if(effects.begin(),effects.end(),[&](const auto& effect) { return effect.id == m_effectId; });
        if (selected == effects.end() || (selected->kind != "stabilize" && selected->kind != "trackedMask")
            || (selected->kind == "stabilize") != (m_track.settings.kind == FrameMotionKind::camera)) return fail(QStringLiteral("效果类型已改变，请重新选择。"));
        // 种子帧改变后，旧轮廓仍属于旧坐标系；未经明确选择，不把它解释为新起帧的形状。
        if (selected->mask && selected->motion && selected->motion->firstFrame != m_track.firstFrame && !resetSeedMask)
            return fail(QStringLiteral("分析起帧已改变，旧遮罩轮廓不能直接沿用。请明确选择按新选区重建种子轮廓，或另建跟踪效果保留旧段。"));
        selected->motion = m_track; selected->firstFrame = m_track.firstFrame;
        const auto& last = m_track.result.observations.last(); selected->endFrame = last.sourceFrame+(last.located ? 1 : 0); selected->enabled = true;
        if (selected->mask && (resetSeedMask || (selected->mask->keys.isEmpty() && selected->mask->contours.size() == 1
            && selected->mask->contours[0].points == QPolygonF{{0,0},{1,0},{1,1},{0,1}}))) {
            const auto region = m_track.result.observations[0].region;
            selected->mask->keys.clear(); selected->mask->contours = {selected->mask->contours.first()};
            selected->mask->contours[0].points = {region.topLeft(),region.topRight(),region.bottomRight(),region.bottomLeft()};
        }
        qint64 sourceFrames = 0;
        for (const auto& track : sequence->videoTracks) for (const auto& clip : track.clips) if (clip.id == m_clipId) sourceFrames = clip.sourceFrameCount;
        if (!project::validateSequenceVideoEffects(effects,sourceFrames,&error))
            return fail(error+QStringLiteral(" 已有关键帧不会自动删除；请先调整其范围。"));
        return {{"ready",true},{"effects",project::sequenceVideoEffectsJson(effects).toVariantList()},{"partial",!m_track.result.complete}};
    } catch (const std::exception& failure) { return fail(QString::fromUtf8(failure.what())); }
}
bool SequenceMotionController::start() { return startWithConsent({}); }
bool SequenceMotionController::confirmLimited(const QString& digest, bool accepted)
{
    return !busy() && accepted && m_status == "confirmation_required" && !digest.isEmpty()
        && digest == m_compatibility["digest"].toString() && startWithConsent(digest);
}
bool SequenceMotionController::startWithConsent(const QString& consent)
{
    if (busy() || !selected()) return false;
    project::ProjectInfo info; project::ProjectDraft draft; QString error;
    if (!m_projects->captureEditSequence(m_baseline,&info,&draft,&error)) { contextChanged(); return false; }
    const auto version = m_input.versionId;
    for (auto& sequence : draft.editSequences) if (sequence.versionId == version) sequence = m_input;
    m_track.result = {}; m_compatibility.clear();
    if (!m_projects->beginAudioIo()) { m_status = "failed"; m_message = m_projects->errorMessage(); emit changed(); return false; }
    m_runningKey = m_key; m_timedOut = false; m_cancelled = std::make_shared<std::atomic_bool>(false); m_outcome = std::make_shared<SequenceMotionOutcome>();
    m_thread = QThread::create([info,draft,version,settings=m_track.settings,maximum=m_maximumDimension,workers=m_workers,consent,cancelled=m_cancelled,outcome=m_outcome] {
        try { *outcome = analyzeSequenceMotionInput(info,draft,version,settings,maximum,workers,*cancelled,consent); }
        catch (...) { outcome->error = QStringLiteral("运动分析异常结束，请重新分析。"); }
    });
    connect(m_thread,&QThread::finished,this,&SequenceMotionController::finish);
    m_status = "preparing"; m_message = QStringLiteral("正在核验原件并逐帧分析，可取消；尚未修改效果。");
    m_timeout.start(std::max(1,m_workers.timeoutMilliseconds)); m_thread->start(); emit changed(); return true;
}
void SequenceMotionController::cancel()
{
    if (!busy()) return;
    m_timeout.stop(); m_cancelled->store(true); m_track.result = {}; m_compatibility.clear();
    m_status = "cancelling"; m_message = QStringLiteral("正在停止运动分析…"); emit changed();
}
void SequenceMotionController::clear()
{
    cancel(); m_key.clear(); m_baseline.clear(); m_input = {}; m_track = {}; m_compatibility.clear();
    m_clipId.clear(); m_effectId.clear(); m_status = "idle"; m_message.clear(); emit changed();
}
void SequenceMotionController::contextChanged()
{
    if (m_baseline.isEmpty()) return;
    project::ProjectInfo info; project::ProjectDraft draft;
    if (m_projects->captureEditSequence(m_baseline,&info,&draft,nullptr)) return;
    clear(); m_status = "stale"; m_message = QStringLiteral("作品、分集或剪辑已改变，旧轨迹候选已清除。"); emit changed();
}
void SequenceMotionController::finish()
{
    m_timeout.stop(); contextChanged(); m_thread->deleteLater(); m_thread = nullptr; m_projects->endAudioIo();
    if (m_runningKey != m_key) { emit changed(); return; }
    if (m_cancelled->load()) {
        m_status = m_timedOut ? "failed" : "cancelled"; m_message = m_timedOut ? QStringLiteral("运动分析超时，请缩小范围或分析尺寸后重试。") : QStringLiteral("运动分析已取消，未采用结果。");
    } else if (!m_outcome->success) {
        m_status = m_outcome->confirmationNeeded ? "confirmation_required" : "failed"; m_message = m_outcome->error; m_compatibility = m_outcome->compatibility;
    } else {
        m_track.result = m_outcome->analysis; m_compatibility = m_outcome->compatibility;
        m_status = m_track.result.complete ? "ready" : "partial";
        m_message = m_track.result.complete ? QStringLiteral("分析完成，请逐帧检查后采用到待保存效果。")
            : QStringLiteral("跟踪中途丢失。可重新指定区域，或明确只采用成功范围；未修改正式内容。");
    }
    emit changed();
}
}
