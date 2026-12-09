#include "mediaextractioncontroller.h"
#include "decodedmediaprobeclient.h"
#include "verifiedmediasnapshot.h"
#include "../project/projectcontroller.h"
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <algorithm>

namespace sceneforge::media {
MediaExtractionController::MediaExtractionController(project::ProjectController* projects, QObject* parent, QString workerPath)
    : QObject(parent), m_projects(projects), m_worker(workerPath.isEmpty() ? defaultMediaProbeWorker() : std::move(workerPath))
{
    connect(projects, &project::ProjectController::draftChanged, this, [this] {
        if (busy()) { m_cancelled->store(true); m_message = QStringLiteral("作品内容已变化，正在丢弃过期提取结果…"); emit changed(); }
    });
    connect(projects, &project::ProjectController::projectChanged, this, [this] { if (busy()) cancel(); });
    connect(projects, &project::ProjectController::episodeChanged, this, [this] { if (busy()) cancel(); });
}
MediaExtractionController::~MediaExtractionController()
{
    if (m_thread) { m_cancelled->store(true); m_thread->wait(); delete m_thread; m_projects->endAudioIo(); }
}
bool MediaExtractionController::start(const QVariantMap& baseline, const QString& assetId, int streamIndex,
    const QUrl& destination, qint64 frameIndex, bool frame)
{
    if (busy() || !destination.isLocalFile() || streamIndex < 0 || streamIndex > 255) return false;
    project::ProjectInfo info; project::ProjectDraft draft; QString error;
    if (!m_projects->captureEditSequence(baseline, &info, &draft, &error)) { m_status = "failed"; m_message = error; emit changed(); return false; }
    const auto asset = std::find_if(draft.mediaAssets.cbegin(), draft.mediaAssets.cend(), [&](const auto& a) { return a.id == assetId; });
    if (asset == draft.mediaAssets.cend()) { m_status = "failed"; m_message = QStringLiteral("当前作品中找不到所选素材。"); emit changed(); return false; }
    if (frame && frameIndex < 0) { m_status = "failed"; m_message = QStringLiteral("请输入非负视频帧号。"); emit changed(); return false; }
    if (!m_projects->beginAudioIo()) { m_status = "failed"; m_message = m_projects->errorMessage(); emit changed(); return false; }
    m_cancelled = std::make_shared<std::atomic_bool>(false); m_error = std::make_shared<QString>();
    m_artifact = std::make_shared<MediaExtractionArtifact>(); m_destination = destination; m_frame = frame;
    const auto worker = m_worker; const auto root = info.path; const auto selected = *asset; const auto target = destination.toLocalFile();
    const auto cancelled = m_cancelled; const auto artifact = m_artifact; const auto errorPtr = m_error;
    m_thread = QThread::create([worker, root, selected, streamIndex, frameIndex, target, cancelled, artifact, errorPtr, frame] {
        VerifiedMediaSnapshot snapshot;
        if (!snapshot.prepare(root, selected, 2LL * 1024 * 1024 * 1024, *cancelled, errorPtr.get())) return;
        DecodedProbeRequest request{snapshot.path(), selected.sha256, selected.fileSize, streamIndex, 120000};
        DecodedStreamProbe probe;
        if (!probeMediaInWorker(worker, request, *cancelled, &probe, errorPtr.get())) return;
        if ((frame && !artifact->prepareFrame(worker, request, probe, frameIndex, *cancelled, errorPtr.get()))
            || (!frame && !artifact->prepareAudio(worker, request, probe, *cancelled, errorPtr.get()))) return;
        if (!snapshot.verifyOriginal(*cancelled, errorPtr.get())) return;
        const QJsonObject provenance{{"sourceAssetId", selected.id}, {"sourceName", selected.sourceName},
            {"sourceSha256", selected.sha256}, {"sourceFileSize", selected.fileSize}, {"sourceStreamIndex", streamIndex},
            {"sourceMediaType", selected.mediaType}, {"rightsStatus", selected.rightsStatus}, {"sourceFormat", selected.format}};
        if (!publishMediaExtraction(*artifact, target, frame ? 512LL * 1024 * 1024 : 1024LL * 1024 * 1024,
                provenance, *cancelled, errorPtr.get()) && errorPtr->isEmpty())
            *errorPtr = QStringLiteral("提取结果无法原子发布，未保留部分文件。");
    });
    connect(m_thread, &QThread::finished, this, &MediaExtractionController::finish);
    m_status = "extracting"; m_message = frame ? QStringLiteral("正在完整解码并提取指定画面，可取消…") : QStringLiteral("正在完整解码并提取声音，可取消…");
    m_output = QUrl(); m_kind.clear(); emit changed(); m_thread->start(); return true;
}
bool MediaExtractionController::extractFrame(const QVariantMap& baseline, const QString& assetId, int streamIndex, qint64 frameIndex, const QUrl& destination)
{ return start(baseline, assetId, streamIndex, destination, frameIndex, true); }
bool MediaExtractionController::extractAudio(const QVariantMap& baseline, const QString& assetId, int streamIndex, const QUrl& destination)
{ return start(baseline, assetId, streamIndex, destination, 0, false); }
void MediaExtractionController::cancel() { if (busy()) { m_cancelled->store(true); m_message = QStringLiteral("正在取消提取…"); emit changed(); } }
void MediaExtractionController::reset() { if (busy()) cancel(); else { m_status = "idle"; m_message.clear(); m_kind.clear(); m_output = QUrl(); emit changed(); } }
void MediaExtractionController::finish()
{
    m_thread->deleteLater(); m_thread = nullptr; m_projects->endAudioIo();
    if (m_cancelled->load()) { m_status = "cancelled"; m_message = QStringLiteral("提取已取消，未保留部分结果。"); }
    else if (!m_error->isEmpty()) { m_status = "failed"; m_message = *m_error; }
    else { m_status = "completed"; m_message = QStringLiteral("提取完成，已独立核验输出摘要且未修改原件。"); m_kind = m_artifact->kind(); m_output = QUrl::fromLocalFile(m_destination.toLocalFile()); }
    m_artifact.reset(); emit changed();
}
} // namespace sceneforge::media
