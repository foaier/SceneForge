#include "mediacapabilitycontroller.h"
#include "decodedmediaprobeclient.h"
#include "verifiedmediasnapshot.h"
#include "../project/projectcontroller.h"
#include <QDateTime>
#include <algorithm>

namespace sceneforge::media {
MediaCapabilityController::MediaCapabilityController(project::ProjectController* projects, QObject* parent, QString workerPath)
    : QObject(parent), m_projects(projects), m_worker(workerPath.isEmpty() ? defaultMediaProbeWorker() : std::move(workerPath))
{
    connect(projects, &project::ProjectController::draftChanged, this, &MediaCapabilityController::invalidate);
    connect(projects, &project::ProjectController::projectChanged, this, &MediaCapabilityController::invalidate);
    connect(projects, &project::ProjectController::episodeChanged, this, &MediaCapabilityController::invalidate);
}
MediaCapabilityController::~MediaCapabilityController()
{
    if (m_thread) { m_cancelled->store(true); m_thread->wait(); delete m_thread; m_projects->endAudioIo(); }
}
QVariantList MediaCapabilityController::assets(const QVariantMap& baseline) const
{
    project::ProjectInfo info; project::ProjectDraft draft;
    if (!m_projects->captureEditSequence(baseline, &info, &draft, nullptr)) return {};
    QVariantList result;
    for (const auto& asset : draft.mediaAssets) if (asset.mediaType == "video" || asset.mediaType == "audio") result.append(QVariantMap{
        {"id", asset.id}, {"label", asset.sourceName}, {"registeredType", asset.mediaType},
        {"registeredBytes", asset.fileSize}, {"rightsStatus", asset.rightsStatus}});
    return result;
}
bool MediaCapabilityController::inspect(const QVariantMap& baseline, const QString& assetId, int streamIndex)
{
    if (busy()) return false;
    reset();
    const auto fail = [&](const QString& message) { m_status = "failed"; m_message = message; emit changed(); return false; };
    if (streamIndex < -1 || streamIndex > 255) return fail(QStringLiteral("请选择媒体流，或先查看流清单。"));
    project::ProjectInfo info; project::ProjectDraft draft; QString error;
    if (!m_projects->captureEditSequence(baseline, &info, &draft, &error)) return fail(error);
    const auto version = baseline.value("sequence").toMap().value("versionId").toString();
    const auto sequence = std::find_if(draft.editSequences.cbegin(), draft.editSequences.cend(), [&](const auto& value) { return value.versionId == version; });
    const auto asset = std::find_if(draft.mediaAssets.cbegin(), draft.mediaAssets.cend(), [&](const auto& value) { return value.id == assetId; });
    if (sequence == draft.editSequences.cend() || asset == draft.mediaAssets.cend()) return fail(QStringLiteral("当前版本或登记素材已不存在，请重新读取。"));
    if (!m_projects->beginAudioIo()) return fail(m_projects->errorMessage());
    const project::SequenceFormat target{sequence->width, sequence->height, sequence->channels, sequence->frameRate};
    m_baseline = baseline; m_invalidated = false; m_discarded = false;
    m_cancelled = std::make_shared<std::atomic_bool>(false); m_result = std::make_shared<Result>();
    m_thread = QThread::create([root = info.path, asset = *asset, streamIndex, target, worker = m_worker,
        cancelled = m_cancelled, result = m_result] {
        try {
            VerifiedMediaSnapshot snapshot;
            if (!snapshot.prepare(root, asset, 2LL * 1024 * 1024 * 1024, *cancelled, &result->error)) return;
            const DecodedProbeRequest request{snapshot.path(), asset.sha256, asset.fileSize, std::max(0, streamIndex)};
            MediaStreamInventory inventory;
            if (!inspectMediaStreamsInWorker(worker, request, *cancelled, &inventory, &result->error)) return;
            QVariantMap report = describeMediaCompatibility({}, target);
            if (streamIndex >= 0) {
                if (streamIndex >= inventory.streams.size()) result->error = QStringLiteral("选定媒体流不存在，请重新查看流清单。 ");
                else {
                    const auto& stream = inventory.streams[streamIndex];
                    if (!stream.decoderAvailable || stream.attachedPicture || (stream.type != "audio" && stream.type != "video"))
                        result->error = QStringLiteral("此流不能用于当前音画处理；字幕可另存字幕文件，封面可另存静态图，其他编码请另存兼容副本。 ");
                    else {
                        DecodedStreamProbe probe;
                        if (probeMediaInWorker(worker, request, *cancelled, &probe, &result->error)) report = describeMediaCompatibility(probe, target);
                    }
                }
            }
            QString originalError;
            if (!snapshot.verifyOriginal(*cancelled, &originalError) || cancelled->load()) {
                result->error = originalError; return;
            }
            result->streams = describeMediaStreams(inventory); result->report = std::move(report);
            result->report.insert("assetId", asset.id); result->report.insert("sourceName", asset.sourceName);
            result->report.insert("container", inventory.container); result->report.insert("registeredBytes", asset.fileSize);
            result->report.insert("selectedStream", streamIndex); result->report.insert("rightsStatus", asset.rightsStatus);
            const auto selectedStream = std::find_if(inventory.streams.cbegin(), inventory.streams.cend(),
                [&](const auto& stream) { return stream.index == streamIndex; });
            if (selectedStream != inventory.streams.cend()) result->report.insert("mediaType", selectedStream->type);
            result->success = result->error.isEmpty();
        } catch (...) { result->error = QStringLiteral("媒体检查异常；未采用未完成的属性，作品和原件保持不变。 "); }
    });
    connect(m_thread, &QThread::finished, this, &MediaCapabilityController::finish);
    m_status = "checking"; m_message = streamIndex < 0 ? QStringLiteral("正在读取容器流清单，可取消…")
        : QStringLiteral("正在完整解码选定流并检查支持范围，可取消…");
    m_thread->start(); emit changed(); return true;
}
void MediaCapabilityController::cancel()
{
    if (!busy()) return;
    m_cancelled->store(true); m_message = QStringLiteral("正在取消媒体检查…"); emit changed();
}
void MediaCapabilityController::reset()
{
    m_streams.clear(); m_report.clear(); m_checkedAt.clear();
    if (busy()) { m_discarded = true; cancel(); }
    else { m_baseline.clear(); m_status = "idle"; m_message.clear(); }
    emit changed();
}
void MediaCapabilityController::invalidate()
{
    if (m_baseline.isEmpty() || m_invalidated) return;
    project::ProjectInfo info; project::ProjectDraft draft;
    if (m_projects->captureEditSequence(m_baseline, &info, &draft, nullptr)) return;
    m_invalidated = true; m_streams.clear(); m_report.clear(); m_checkedAt.clear();
    if (busy()) cancel();
    else { m_status = "stale"; m_message = QStringLiteral("作品或版本已变化，请重新读取并核验。 "); emit changed(); }
}
void MediaCapabilityController::finish()
{
    invalidate(); m_thread->deleteLater(); m_thread = nullptr; m_projects->endAudioIo();
    if (m_discarded) { m_status = "idle"; m_message.clear(); m_baseline.clear(); }
    else if (m_invalidated) { m_status = "stale"; m_message = QStringLiteral("作品已变化，旧核验结果已丢弃。 "); }
    else if (m_cancelled->load()) { m_status = "cancelled"; m_message = QStringLiteral("媒体检查已取消，未完成的属性仍为未知。 "); }
    else {
        m_streams = m_result->streams; m_report = m_result->report;
        m_status = m_result->success ? "completed" : "failed";
        if (!m_report.isEmpty()) m_checkedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
        m_message = m_result->success ? QStringLiteral("本次检查完成。结果只适用于本次文件内容；外部文件变化后请重新核验。授权状态沿用登记，不由媒体检查推断。 ")
            : m_result->error + QStringLiteral(" 未确认的字段保持未知；可检查文件或另存兼容副本后重试。 ");
    }
    emit changed();
}
} // 命名空间 sceneforge::media
