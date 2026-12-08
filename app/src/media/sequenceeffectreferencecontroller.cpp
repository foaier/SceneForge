#include "sequenceeffectreferencecontroller.h"
#include "framecolorsample.h"
#include "../project/projectcontroller.h"
#include "../project/sequenceeffectinputplan.h"
#include "../project/editsequencecodec.h"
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
SequenceEffectReferenceController::SequenceEffectReferenceController(project::ProjectController* projects,
    QObject* parent, SequenceEffectReferenceWorkers workers)
    : QObject(parent), m_projects(projects), m_workers(std::move(workers))
{
    const QDir root(QCoreApplication::applicationDirPath());
    if (m_workers.probe.isEmpty()) m_workers.probe = root.filePath("media-probe/SceneForgeMediaProbeWorker.exe");
    if (m_workers.picture.isEmpty()) m_workers.picture = root.filePath("sequence-video/SceneForgePictureWorker.exe");
    m_timeout.setSingleShot(true);
    connect(&m_timeout, &QTimer::timeout, this, [this] { m_timedOut = true; cancel(); });
    connect(projects, &project::ProjectController::draftChanged, this, &SequenceEffectReferenceController::contextChanged);
    connect(projects, &project::ProjectController::projectChanged, this, &SequenceEffectReferenceController::contextChanged);
    connect(projects, &project::ProjectController::episodeChanged, this, &SequenceEffectReferenceController::contextChanged);
}
SequenceEffectReferenceController::~SequenceEffectReferenceController()
{
    if (m_thread) { m_cancelled->store(true); m_thread->wait(); delete m_thread; m_projects->endAudioIo(); }
}
bool SequenceEffectReferenceController::select(const QVariantMap& baseline, const QString& clipId,
    const QString& effectId, const QVariantList& effects, double sourceFrame)
{
    const auto fail = [&](const QString& text) { clear(); m_status = "failed"; m_message = text; emit changed(); return false; };
    if (!std::isfinite(sourceFrame) || sourceFrame < 0 || sourceFrame > 86400LL * 240 || std::floor(sourceFrame) != sourceFrame)
        return fail(QStringLiteral("素材参照需要有效的原素材整数帧号。"));
    project::ProjectInfo info; project::ProjectDraft draft; QString error;
    if (!m_projects->captureEditSequence(baseline, &info, &draft, &error)) return fail(error);
    const auto version = baseline.value("sequence").toMap().value("versionId").toString();
    const auto found = std::find_if(draft.editSequences.cbegin(), draft.editSequences.cend(), [&](const auto& value) { return value.versionId == version; });
    if (found == draft.editSequences.cend()) return fail(QStringLiteral("所选剪辑版本已不存在。"));
    project::EditSequenceDraft reference;
    try {
        if (!project::makeSequenceEffectInputFrame(*found, clipId, effectId,
            project::readSequenceVideoEffects(QJsonValue::fromVariant(effects)), qint64(sourceFrame), &reference, &error)) return fail(error);
    } catch (const std::exception& failure) { return fail(QString::fromUtf8(failure.what())); }
    QByteArray encoded;
    if (!project::encodeEditSequence(reference, &encoded, &error)) return fail(error);
    const auto identity = QJsonDocument(QJsonObject{{"baseline", QJsonObject::fromVariantMap(baseline)},
        {"effectId", effectId}, {"input", QString::fromUtf8(encoded)}}).toJson(QJsonDocument::Compact);
    const auto key = QString::fromLatin1(QCryptographicHash::hash(identity, QCryptographicHash::Sha256).toHex());
    if (key == m_key) return true;
    cancel(); m_key = key; m_baseline = baseline; m_reference = std::move(reference);
    m_image.clear(); m_compatibility.clear(); m_status = "selected";
    m_message = QStringLiteral("点击读取当前帧，在素材画面上调整效果。"); emit changed(); return true;
}
void SequenceEffectReferenceController::clear()
{
    cancel(); m_key.clear(); m_baseline.clear(); m_reference = {};
    m_image.clear(); m_compatibility.clear(); m_status = "idle"; m_message.clear(); emit changed();
}
bool SequenceEffectReferenceController::start() { return startWithConsent({}); }
QVariantMap SequenceEffectReferenceController::sampleColor(const QString& requestKey, double x, double y, double width, double height) const
{
    if (busy() || m_status != "ready" || requestKey.isEmpty() || requestKey != m_key || m_image.isEmpty())
        return {{"ready", false}, {"error", QStringLiteral("取色参照已变化或尚未就绪，请重新读取当前帧。")}};
    // 图像由本机已核验画面生成；不接受调用方传来的任意 URL 或未经限制的图像文件。
    const auto image = QImage::fromData(QByteArray::fromBase64(m_image.mid(m_image.indexOf(',') + 1).toLatin1()), "PNG");
    FrameColorSample sampled; QString error;
    if (!sampleDisplayColor(image, {x, y, width, height}, &sampled, &error)) return {{"ready", false}, {"error", error}};
    return {{"ready", true}, {"requestKey", requestKey}, {"red", sampled.color[0]}, {"green", sampled.color[1]}, {"blue", sampled.color[2]},
        {"left", sampled.pixels.x()}, {"top", sampled.pixels.y()}, {"width", sampled.pixels.width()}, {"height", sampled.pixels.height()},
        {"visiblePixels", sampled.visiblePixels}};
}
bool SequenceEffectReferenceController::confirmLimited(const QString& digest, bool accepted)
{
    if (busy() || !accepted || m_status != "confirmation_required" || digest.isEmpty()
        || digest != m_compatibility.value("digest").toString()) return false;
    return startWithConsent(digest);
}
bool SequenceEffectReferenceController::startWithConsent(const QString& consent)
{
    if (busy() || !selected()) return false;
    project::ProjectInfo info; project::ProjectDraft draft; QString error;
    if (!m_projects->captureEditSequence(m_baseline, &info, &draft, &error)) { contextChanged(); return false; }
    const auto version = m_reference.versionId;
    for (auto& sequence : draft.editSequences) if (sequence.versionId == version) sequence = m_reference;
    if (!m_projects->beginAudioIo()) {
        m_status = "failed"; m_message = m_projects->errorMessage(); m_image.clear(); m_compatibility.clear(); emit changed(); return false;
    }
    m_runningKey = m_key; m_timedOut = false; m_image.clear(); m_compatibility.clear();
    m_cancelled = std::make_shared<std::atomic_bool>(false); m_result = std::make_shared<SequenceEffectReferenceResult>();
    m_thread = QThread::create([info, draft, version, workers = m_workers, consent, cancelled = m_cancelled, result = m_result] {
        try { *result = renderSequenceEffectReference(info, draft, version, workers, *cancelled, consent); }
        catch (...) { result->error = QStringLiteral("读取素材参照异常结束，请重新读取。"); }
    });
    connect(m_thread, &QThread::finished, this, &SequenceEffectReferenceController::finish);
    m_status = "preparing"; m_message = QStringLiteral("正在核验原件并读取当前帧，可取消；形状编辑仍可继续。");
    m_timeout.start(std::max(1, m_workers.timeoutMilliseconds)); m_thread->start(); emit changed(); return true;
}
void SequenceEffectReferenceController::cancel()
{
    if (!busy()) return;
    m_timeout.stop(); m_cancelled->store(true); m_image.clear(); m_compatibility.clear();
    m_status = "cancelling"; m_message = QStringLiteral("正在停止读取素材参照…"); emit changed();
}
void SequenceEffectReferenceController::contextChanged()
{
    if (m_baseline.isEmpty()) return;
    project::ProjectInfo info; project::ProjectDraft draft;
    if (m_projects->captureEditSequence(m_baseline, &info, &draft, nullptr)) return;
    clear(); m_status = "stale"; m_message = QStringLiteral("作品、分集或剪辑已变化，旧素材参照已清除。"); emit changed();
}
void SequenceEffectReferenceController::finish()
{
    m_timeout.stop(); contextChanged(); m_thread->deleteLater(); m_thread = nullptr; m_projects->endAudioIo();
    // 即使取消恰好晚于工作线程完成，也不能把旧选择对应的图像交给新轮廓。
    if (m_runningKey != m_key) { emit changed(); return; }
    if (m_cancelled->load()) {
        m_status = m_timedOut ? "failed" : "cancelled";
        m_message = m_timedOut ? QStringLiteral("素材参照准备超时，请缩小素材后重试。") : QStringLiteral("已取消读取素材参照。");
    } else if (!m_result->success) {
        m_status = m_result->confirmationNeeded ? "confirmation_required" : "failed";
        m_message = m_result->error; m_compatibility = m_result->compatibility;
    } else {
        m_status = "ready"; m_image = m_result->imageSource; m_compatibility = m_result->compatibility;
        m_message = QStringLiteral("当前帧已核验；只显示当前效果之前的素材画面，透明区域显示黑底。");
    }
    emit changed();
}
} // 命名空间 sceneforge::media
