#include "sequenceexportcontroller.h"
#include "sequenceformatinspector.h"
#include "subtitlecues.h"

#include "decodedmediaprobeclient.h"
#include "mediastreaminventory.h"
#include "mediaworkerclient.h"
#include "sequencecompatibility.h"
#include "sequencemixsnapshot.h"
#include "sequencemediasession.h"
#include "sequencerendersnapshot.h"
#include "../platform/mediaworkerprocessguard.h"
#include "../platform/mediatemporarydirectory.h"
#include "../project/projectcontroller.h"

#include <QCryptographicHash>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSaveFile>
#include <QTemporaryFile>
#include <QDir>
#include <QtEndian>
#include <algorithm>
#include <cstring>
#include <limits>

namespace sceneforge::media {
namespace {
constexpr int maximumOutputValidationMilliseconds = maximumMediaWorkerTimeoutMilliseconds;
constexpr int maximumExportMilliseconds = 12 * 60 * 60 * 1000;

bool fail(QString* error, const QString& text)
{ if (error) *error = text; return false; }

bool integer(const QJsonValue& value, qint64 minimum, qint64 maximum, qint64* output = nullptr)
{
    const auto number = value.toDouble(std::numeric_limits<double>::quiet_NaN());
    if (!value.isDouble() || number < minimum || number > maximum || number != double(value.toInteger(minimum - 1))) return false;
    if (output) *output = qint64(number);
    return true;
}

bool validDigest(const QString& value)
{
    return value.size() == 64 && std::all_of(value.cbegin(), value.cend(), [](QChar c) {
        return (c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'f');
    });
}

bool hashFile(const QString& path, qint64 maximumBytes, const std::atomic_bool& cancelled,
    qint64* byteCount, QString* digest, QString* error)
{
    QFile file(path);
    const QFileInfo info(path);
    if (!info.isFile() || info.isSymLink() || info.isJunction() || !file.open(QIODevice::ReadOnly)
        || file.size() <= 0 || file.size() > maximumBytes) return fail(error, QStringLiteral("成片文件缺失或超过 8 GiB 上限。"));
    const auto size = file.size();
    QCryptographicHash hash(QCryptographicHash::Sha256);
    qint64 read = 0;
    while (!file.atEnd()) {
        if (cancelled.load()) return fail(error, QStringLiteral("成片复核已取消。"));
        const auto block = file.read(1024 * 1024);
        if (block.isEmpty() || block.size() > size - read) return fail(error, QStringLiteral("成片摘要读取失败或长度变化。"));
        read += block.size(); hash.addData(block);
    }
    if (read != size || file.size() != size || file.error() != QFileDevice::NoError)
        return fail(error, QStringLiteral("成片文件在复核期间发生变化。"));
    if (byteCount) *byteCount = size;
    if (digest) *digest = QString::fromLatin1(hash.result().toHex());
    return true;
}

bool readProgress(const QString& path, qint64 total, qint64 previous, qint64* next)
{
    const QFileInfo info(path);
    if (!info.isFile() || info.isSymLink() || info.isJunction() || info.size() <= 0 || info.size() > 256) return false;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return false;
    QJsonParseError parse; const auto document = QJsonDocument::fromJson(file.read(257), &parse);
    if (parse.error != QJsonParseError::NoError || !document.isObject()) return false;
    const auto object = document.object(); qint64 done = 0, claimedTotal = 0;
    if (object.size() != 3 || object["formatVersion"] != QJsonValue(1)
        || !integer(object["done"], 0, total, &done) || !integer(object["total"], 1, total, &claimedTotal)
        || claimedTotal != total || done < previous) return false;
    *next = done; return true;
}

bool validateWorkerDirectory(const QString& path, QString* error)
{
    const QFileInfo worker(path);
    if (!worker.isAbsolute() || !worker.isFile() || worker.isSymLink() || worker.isJunction()
        || worker.absoluteFilePath() != worker.canonicalFilePath())
        return fail(error, QStringLiteral("本机成片工作进程不存在或路径不可信。"));
    const auto root = worker.absolutePath();
    for (const auto* name : {"libmlt-7.dll", "libmlt++-7.dll", "Qt6Core.dll", "Qt6Gui.dll", "libgcc_s_seh-1.dll",
             "libstdc++-6.dll", "libwinpthread-1.dll", "avcodec-62.dll", "avformat-62.dll", "avutil-60.dll",
             "swresample-6.dll", "swscale-9.dll", "avfilter-11.dll", "modules/libmltcore.dll",
             "modules/libmltavformat.dll", "data/profiles/atsc_1080p_25", "imageformats/qjpeg.dll"}) {
        const QFileInfo dependency(QDir(root).filePath(QLatin1String(name)));
        if (!dependency.isFile() || dependency.isSymLink() || dependency.isJunction()
            || dependency.absoluteFilePath() != dependency.canonicalFilePath())
            return fail(error, QStringLiteral("成片工作进程缺少经过固定的运行库或模块，未启动任务。"));
    }
    return true;
}

bool readWorkerReceipt(const QJsonObject& object, const QByteArray& requestBytes,
    const SequenceExportPlan& plan, int outputChannels, qint64* byteCount, QString* digest, QString* error)
{
    qint64 bytes = 0;
    const auto failReceipt = [&] { return fail(error, QStringLiteral("成片工作进程的媒体回执与导出计划不符。")); };
    if (object.size() != 16 || object["formatVersion"] != QJsonValue(1)
        || object["requestSha256"] != QJsonValue(QString::fromLatin1(QCryptographicHash::hash(requestBytes, QCryptographicHash::Sha256).toHex()))
        || !integer(object["byteCount"], 1, maximumSequenceExportFileBytes, &bytes)
        || object["frameCount"] != QJsonValue(plan.outputFrameCount)
        || object["width"] != QJsonValue(plan.encodedSize.width()) || object["height"] != QJsonValue(plan.encodedSize.height())
        || object["rateNumerator"] != QJsonValue(plan.frameRate.numerator) || object["rateDenominator"] != QJsonValue(plan.frameRate.denominator)
        || object["audioSampleCount"] != QJsonValue(plan.audioSampleCount) || object["audioSampleRate"] != QJsonValue(48000)
        || object["audioChannels"] != QJsonValue(outputChannels) || object["colorSpace"] != QJsonValue("bt709")
        || object["container"] != QJsonValue(sequenceExportContainer(plan.profile))
        || object["videoCodec"] != QJsonValue(sequenceExportVideoCodec(plan.profile))
        || object["audioCodec"] != QJsonValue(sequenceExportAudioCodec(plan.profile)) || !object["fileSha256"].isString()
        || !validDigest(object["fileSha256"].toString())) return failReceipt();
    *byteCount = bytes; *digest = object["fileSha256"].toString();
    return true;
}

bool verifyEncodedMedia(const QString& worker, const QString& path, const QByteArray& sha,
    qint64 size, const SequenceExportPlan& plan, int channels, const std::atomic_bool& cancelled,
    const QString& expectedFileMetadata, QVariantMap* output, QString* error)
{
    DecodedProbeRequest request{path, QString::fromLatin1(sha.toHex()), size, 0, maximumOutputValidationMilliseconds, true};
    MediaStreamInventory inventory;
    if (!inspectMediaStreamsInWorker(worker, request, cancelled, &inventory, error)) return false;
    int videoIndex = -1, audioIndex = -1;
    for (const auto& stream : inventory.streams) {
        if (stream.type == "video" && !stream.attachedPicture) {
            if (stream.codec != sequenceExportVideoCodec(plan.profile))
                return fail(error, QStringLiteral("成片视频编码与所选交付格式不符，未发布。"));
            if (videoIndex >= 0) return fail(error, QStringLiteral("成片包含多条视频流，未发布。"));
            videoIndex = stream.index;
        } else if (stream.type == "audio") {
            if (stream.codec != sequenceExportAudioCodec(plan.profile))
                return fail(error, QStringLiteral("成片声音编码与所选交付格式不符，未发布。"));
            if (audioIndex >= 0) return fail(error, QStringLiteral("成片包含多条声音流，未发布。"));
            audioIndex = stream.index;
        }
    }
    if (videoIndex < 0 || audioIndex < 0) return fail(error, QStringLiteral("成片缺少可核验的视频或声音流。"));
    DecodedStreamProbe video, audio;
    request.streamIndex = videoIndex;
    request.trimAudioPadding = false;
    if (!probeMediaInWorker(worker, request, cancelled, &video, error)) return false;
    request.streamIndex = audioIndex;
    request.trimAudioPadding = true;
    if (!probeMediaInWorker(worker, request, cancelled, &audio, error)) return false;
    if (video.attributes.value("sceneForgeProvenance").toString() != expectedFileMetadata)
        return fail(error, QStringLiteral("独立读取的文件内来源标识与交付要求不符，未发布成片。"));
    const auto attributes = video.attributes["video"].toObject();
    if ((plan.profile == "prores_422_hq" && video.attributes["codecProfile"] != QJsonValue("HQ"))
        || (plan.profile == "dnxhr_hqx" && video.attributes["codecProfile"] != QJsonValue("DNXHR HQX")))
        return fail(error, QStringLiteral("成片的实际母版编码档次与所选 HQ/HQX 不符，未发布。"));
    if (video.mediaType != "video" || video.frameCount != plan.outputFrameCount
        || video.width != plan.encodedSize.width() || video.height != plan.encodedSize.height()
        || video.frameRate != plan.frameRate || !video.progressive || !video.constantFrameRate
        || attributes["pixelFormat"] != QJsonValue(plan.profile == "mp4_h264" ? "yuv420p" : "yuv422p10le")
        || attributes["colorSpace"] != QJsonValue("bt709")
        || attributes["colorPrimaries"] != QJsonValue("bt709") || attributes["colorTransfer"] != QJsonValue("bt709")
        || attributes["colorRange"] != QJsonValue("tv"))
        return fail(error, QStringLiteral("成片视频流的完整解码帧数、帧率、尺寸或 Rec.709 属性与计划不符。"));
    if (audio.mediaType != "audio" || audio.sampleRate != 48000 || audio.channels != channels
        || audio.sampleCount != plan.audioSampleCount)
        return fail(error, QStringLiteral("成片声音完整解码结果不符：%1 Hz、%2 声道、%3 个采样；计划为 48000 Hz、%4 声道、%5 个采样。")
            .arg(audio.sampleRate).arg(audio.channels).arg(audio.sampleCount).arg(channels).arg(plan.audioSampleCount));
    if (output) *output = {{"videoFrameCount", video.frameCount}, {"width", video.width}, {"height", video.height},
        {"frameRateNumerator", video.frameRate.numerator}, {"frameRateDenominator", video.frameRate.denominator},
        {"audioSampleCount", audio.sampleCount}, {"audioSampleRate", audio.sampleRate}, {"audioChannels", audio.channels},
        {"colorSpace", attributes["colorSpace"].toString()}, {"colorPrimaries", attributes["colorPrimaries"].toString()},
        {"colorTransfer", attributes["colorTransfer"].toString()}, {"colorRange", attributes["colorRange"].toString()},
        {"pixelFormat", attributes["pixelFormat"].toString()}, {"codecProfile", video.attributes["codecProfile"].toString()},
        {"videoSha256", video.sha256}, {"audioSha256", audio.sha256},
        {"fileLabelStatus", expectedFileMetadata.isEmpty() ? "optional_omitted" : "read_back_matched"},
        {"fileLabel", video.attributes.value("sceneForgeProvenance").toString()}};
    return true;
}

bool copyAndPublish(const QString& source, const QString& destination, qint64 size, const QString& expectedDigest,
    const std::atomic_bool& cancelled, QString* error)
{
    const QFileInfo target(destination);
    const auto directory = QFileInfo(target.absolutePath()).canonicalFilePath();
    if (directory.isEmpty() || target.exists() || target.isSymLink() || target.isJunction()
        || target.fileName().isEmpty() || QDir::cleanPath(target.absolutePath()) != QDir::cleanPath(directory))
        return fail(error, QStringLiteral("输出目标已被占用或目录位置变化；已有文件保持不变。"));
    QFile input(source);
    QTemporaryFile output(QDir(directory).filePath(QStringLiteral(".sceneforge-output-XXXXXX.mp4")));
    if (!input.open(QIODevice::ReadOnly) || input.size() != size || !output.open())
        return fail(error, QStringLiteral("无法在所选输出目录建立完整成片暂存文件。"));
    QCryptographicHash hash(QCryptographicHash::Sha256); qint64 copied = 0;
    while (!input.atEnd()) {
        if (cancelled.load()) return fail(error, QStringLiteral("成片发布已取消，目标文件保持不变。"));
        const auto block = input.read(1024 * 1024);
        if (block.isEmpty() || output.write(block) != block.size()) return fail(error, QStringLiteral("成片复制失败，未发布部分文件。"));
        copied += block.size(); hash.addData(block);
    }
    if (copied != size || QString::fromLatin1(hash.result().toHex()) != expectedDigest
        || !output.flush() || input.error() != QFileDevice::NoError)
        return fail(error, QStringLiteral("输出目录暂存文件摘要或长度不符，未发布。"));
    output.close(); input.close();
    if (cancelled.load()) return fail(error, QStringLiteral("成片发布已取消，目标文件保持不变。"));
    if (!output.rename(QDir(directory).filePath(target.fileName())))
        return fail(error, QStringLiteral("发布成片失败；已有输出不会被覆盖。"));
    output.setAutoRemove(false);
    return true;
}

bool publishManifest(const QString& path, const QJsonObject& manifest, const std::atomic_bool& cancelled,
    QString* error)
{
    if (cancelled.load()) return fail(error, QStringLiteral("成片发布已取消。"));
    const auto bytes = QJsonDocument(manifest).toJson(QJsonDocument::Indented);
    if (bytes.size() > 1024 * 1024) return fail(error, QStringLiteral("来源与授权记录超过 1 MiB 上限。"));
    const QFileInfo target(path);
    if (target.exists() || target.isSymLink() || target.isJunction())
        return fail(error, QStringLiteral("成片来源记录目标已存在，不会覆盖。"));
    const auto directory = QFileInfo(target.absolutePath()).canonicalFilePath();
    QTemporaryFile temporary(QDir(directory).filePath(QStringLiteral(".sceneforge-record-XXXXXX.json")));
    if (directory.isEmpty() || !temporary.open() || temporary.write(bytes) != bytes.size() || !temporary.flush())
        return fail(error, QStringLiteral("无法写入成片的来源与授权记录。"));
    temporary.close();
    if (cancelled.load() || !temporary.rename(path)) return fail(error, QStringLiteral("成片来源记录未能安全发布。"));
    temporary.setAutoRemove(false);
    return true;
}

void removeManifestIfOwned(const QString& path, const QByteArray& bytes)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() != bytes.size()) return;
    const auto existing = file.read(bytes.size() + 1); file.close();
    if (existing == bytes) QFile::remove(path);
}
}

struct SequenceExportController::Prepared {
    project::ProjectInfo info;
    project::ProjectDraft draft;
    QVariantMap baseline;
    SequenceExportRequest request;
    SequenceExportPlan plan;
    QVariantMap compatibility, report, deliveryTarget, deliveryReview, scope;
    QList<SequenceSubtitleOverlay> deliverySubtitles;
    std::shared_ptr<SequenceMediaSession> session;
    bool requiresLimitedConfirmation = false, limitedConfirmed = false;
};

struct SequenceExportController::Outcome {
    bool success = false, cancelled = false;
    QString error, kind;
    QVariantMap report;
    QUrl output;
    std::shared_ptr<Prepared> prepared;
};

SequenceExportController::SequenceExportController(project::ProjectController* projects, QObject* parent,
    SequenceExportWorkers workers)
    : QObject(parent), m_projects(projects), m_workers(std::move(workers))
{
    const QDir root(QCoreApplication::applicationDirPath());
    if (m_workers.probe.isEmpty()) m_workers.probe = root.filePath("media-probe/SceneForgeMediaProbeWorker.exe");
    if (m_workers.worker.isEmpty()) m_workers.worker = root.filePath("sequence-export/SceneForgeSequenceExportWorker.exe");
    if (m_workers.mix.isEmpty()) m_workers.mix = root.filePath("sequence-engine/SceneForgeSequenceWorker.exe");
    connect(this, &SequenceExportController::progressRequested, this, [this](int value, const QString& text) {
        if (!busy()) return;
        m_progress = std::clamp(value, 0, 100); m_message = text; emit changed();
    }, Qt::QueuedConnection);
    connect(projects, &project::ProjectController::draftChanged, this, &SequenceExportController::contextChanged);
    connect(projects, &project::ProjectController::projectChanged, this, &SequenceExportController::contextChanged);
    connect(projects, &project::ProjectController::episodeChanged, this, &SequenceExportController::contextChanged);
}

SequenceExportController::~SequenceExportController()
{
    if (m_thread) {
        if (m_cancelled) m_cancelled->store(true);
        m_thread->wait(); delete m_thread;
        m_projects->endAudioIo();
    }
}

bool SequenceExportController::parseOptions(const QVariantMap& values, SequenceExportOptions* output, QString* error) const
{
    bool ok = false;
    SequenceExportOptions result;
    result.maximumDimension = values.value("maximumDimension").toInt(&ok);
    if (!ok) return fail(error, QStringLiteral("请选择受支持的输出长边尺寸。"));
    const int numerator = values.value("rateNumerator").toInt(&ok);
    if (!ok) return fail(error, QStringLiteral("输出帧率分子无效。"));
    const int denominator = values.value("rateDenominator").toInt(&ok);
    if (!ok) return fail(error, QStringLiteral("输出帧率分母无效。"));
    result.frameRate = {numerator, denominator};
    result.audioChannels = values.value("audioChannels").toInt(&ok);
    if (!ok) return fail(error, QStringLiteral("输出声道数无效。"));
    result.videoBitrate = values.value("videoBitrate", result.videoBitrate).toInt(&ok);
    if (!ok) return fail(error, QStringLiteral("H.264 目标码率无效。"));
    if (values.contains("profile")) {
        if (values.value("profile").metaType().id() != QMetaType::QString)
            return fail(error, QStringLiteral("成片输出格式无效。"));
        result.profile = values.value("profile").toString();
    }
    *output = result;
    return true;
}

QVariantMap SequenceExportController::plan(const QVariantMap& baseline, const QVariantMap& values) const
{
    SequenceExportOptions options; QString error;
    if (!parseOptions(values, &options, &error)) return {{"ready", false}, {"error", error}};
    project::ProjectInfo info; project::ProjectDraft draft;
    if (!m_projects->captureEditSequence(baseline, &info, &draft, &error)) return {{"ready", false}, {"error", error}};
    const auto version = baseline.value("sequence").toMap().value("versionId").toString();
    for (const auto& sequence : draft.editSequences) if (sequence.versionId == version) {
        SequenceExportPlan prepared;
        if (!makeSequenceExportPlan(sequence, options, &prepared, &error)) return {{"ready", false}, {"error", error}};
        auto report = sequenceExportPlanView(prepared, sequence.frameRate);
        report.insert("versionId", sequence.versionId); report.insert("revisionId", sequence.revisionId);
        return report;
    }
    return {{"ready", false}, {"error", QStringLiteral("请选择一个仍存在的剪辑版本。")}};
}

QVariantList SequenceExportController::deliveryPresets() const
{
    SequenceFormatInspector inspector(m_projects);
    return inspector.deliveryPresets();
}

QVariantMap SequenceExportController::deliveryTarget(const QVariantMap& baseline, const QVariantMap& options) const
{
    const auto output = plan(baseline, options);
    QVariantMap preset;
    for (const auto& value : deliveryPresets()) if (value.toMap().value("id") == options.value("deliveryPresetId")) { preset = value.toMap(); break; }
    return {{"preset", preset}, {"region", options.value("deliveryRegion", QStringLiteral("未指定"))},
        {"requiredFileLabel", options.value("requiredFileLabel", false).toBool()},
        {"requiredVisibleLabel", options.value("requiredVisibleLabel", false).toBool()},
        {"includeFileLabel", options.value("includeFileLabel", false).toBool()},
        {"includeVisibleLabel", options.value("includeVisibleLabel", false).toBool()},
        {"labelPosition", options.value("labelPosition", "top")}, {"labelRequirementSource", options.value("labelRequirementSource", "")},
        {"platform", preset.value("platform", preset.value("label", QStringLiteral("通用交付")))},
        {"contentType", options.value("deliveryContentType", QStringLiteral("一般短视频"))},
        {"scope", QVariantMap{{"subtitles", options.value("includeSubtitles", true)}, {"audio", options.value("includeAudio", true)},
            {"graphics", options.value("includeGraphics", true)}, {"checkSummary", options.value("includeCheckSummary", true)}}},
        {"output", QVariantMap{{"width", output.value("width")}, {"height", output.value("height")},
            {"rateNumerator", output.value("frameRateNumerator")}, {"rateDenominator", output.value("frameRateDenominator")},
            {"profile", options.value("profile", QStringLiteral("mp4_h264"))}, {"audioChannels", options.value("audioChannels")}}}};
}

QVariantMap SequenceExportController::deliveryHistory(const QVariantMap& baseline, const QVariantMap& options) const
{
    return m_projects->deliveryReviewWorkspace(baseline, deliveryTarget(baseline, options));
}

bool SequenceExportController::reviewDeliveryFinding(const QString& findingId, const QString& status, const QString& reason)
{
    if (busy() || !m_prepared || (m_status != "preview" && m_status != "confirmation_required")) return false;
    if (!m_projects->reviewDeliveryFinding(m_prepared->baseline, m_prepared->deliveryTarget,
        m_prepared->deliveryReview.value("recordId").toString(), findingId, status, reason)) return false;
    auto review = m_projects->deliveryReviewWorkspace(m_prepared->baseline, m_prepared->deliveryTarget);
    review.remove("history");
    m_prepared->deliveryReview = review; m_prepared->report.insert("deliveryReview", review);
    m_report.insert("deliveryReview", review); m_acknowledged = false; emit changed(); return true;
}

bool SequenceExportController::prepare(const QVariantMap& baseline, const QVariantMap& values)
{
    if (busy()) return false;
    reset();
    const auto reject = [&](const QString& text) { m_status = "failed"; m_message = text; emit changed(); return false; };
    SequenceExportOptions options; QString error;
    if (!parseOptions(values, &options, &error)) return reject(error);
    auto prepared = std::make_shared<Prepared>();
    if (!m_projects->captureEditSequence(baseline, &prepared->info, &prepared->draft, &error)) return reject(error);
    const auto version = baseline.value("sequence").toMap().value("versionId").toString();
    const auto selected = std::find_if(prepared->draft.editSequences.cbegin(), prepared->draft.editSequences.cend(),
        [&](const auto& sequence) { return sequence.versionId == version; });
    if (selected == prepared->draft.editSequences.cend()) return reject(QStringLiteral("请选择一个仍存在的剪辑版本。"));
    if (!makeSequenceExportPlan(*selected, options, &prepared->plan, &error)) return reject(error);
    prepared->baseline = baseline;
    prepared->request.options = options;
    prepared->deliveryTarget = deliveryTarget(baseline, values);
    prepared->scope = prepared->deliveryTarget.value("scope").toMap();
    prepared->deliveryReview = m_projects->runDeliveryReview(baseline, prepared->deliveryTarget);
    if (!prepared->deliveryReview.value("ready").toBool()) return reject(prepared->deliveryReview.value("error").toString());
    if (prepared->deliveryReview.value("blocked").toBool()) return reject(QStringLiteral("交付预检查存在缺失素材或未满足的必需文件标识，请查看检查历史并修复。"));
    const auto labels = prepared->deliveryReview.value("labels").toMap();
    prepared->request.options.fileMetadata = labels.value("fileMetadata").toString();
    prepared->request.options.visibleLabel = labels.value("visibleText").toString();
    prepared->request.options.labelPosition = labels.value("position", "top").toString();
    prepared->deliveryReview.remove("history");
    m_baseline = baseline; m_invalidated = false; m_timedOut = false;
    if (!m_projects->beginAudioIo()) return reject(m_projects->errorMessage());
    m_cancelled = std::make_shared<std::atomic_bool>(false);
    m_outcome = std::make_shared<Outcome>();
    m_thread = QThread::create([prepared, outcome = m_outcome, workers = m_workers, cancelled = m_cancelled, this] {
        try {
            auto session = std::make_shared<SequenceMediaSession>();
            if (!session->prepare(prepared->info, prepared->draft,
                    prepared->baseline.value("sequence").toMap().value("versionId").toString(),
                    workers.probe, *cancelled, &outcome->error)) return;
            prepared->session = session;
            if (!makeSequenceRenderSnapshot(*session, &prepared->request.snapshot, &outcome->error)) return;
            prepared->deliverySubtitles = prepared->request.snapshot.subtitles;
            // 仅改变本次渲染副本的可见/静音状态，保留时间范围及源版本。
            if (!prepared->scope.value("subtitles").toBool()) {
                prepared->request.snapshot.subtitles.clear();
                for (auto& binding : prepared->request.snapshot.sequence.subtitleBindings) binding.visible = false;
            }
            if (!prepared->scope.value("audio").toBool())
                for (auto& track : prepared->request.snapshot.sequence.audioTracks) track.muted = true;
            if (!prepared->scope.value("graphics").toBool())
                for (auto& track : prepared->request.snapshot.sequence.graphicTracks) track.visible = false;
            SequenceExportPlan actualPlan;
            if (!makeSequenceExportPlan(prepared->request.snapshot.sequence, prepared->request.options, &actualPlan, &outcome->error)
                || actualPlan != prepared->plan) {
                outcome->error = QStringLiteral("素材预检期间剪辑输出计划发生变化，请重新读取版本。"); return;
            }
            SequencePreviewPlan reviewPlan;
            reviewPlan.firstFrame = 0; reviewPlan.endFrame = actualPlan.sourceFrameCount;
            reviewPlan.maximumDimension = prepared->request.options.maximumDimension;
            prepared->compatibility = sequenceCompatibilityReview(*session, reviewPlan);
            if (!prepared->compatibility.value("allowed").toBool()) {
                outcome->error = QStringLiteral("存在不支持或尚未核验的来源，未开始成片导出；请查看来源问题并先转换为受支持的副本。 "); return;
            }
            prepared->requiresLimitedConfirmation = prepared->compatibility.value("requiresConfirmation").toBool();
            QVariantMap report = sequenceExportPlanView(actualPlan, session->plan()->sequence.frameRate);
            report.insert("versionId", session->plan()->sequence.versionId);
            report.insert("revisionId", session->plan()->sequence.revisionId);
            report.insert("compatibility", prepared->compatibility);
            QVariantList sources;
            for (const auto& source : session->decoded().sources) {
                auto asset = std::find_if(session->plan()->assets.cbegin(), session->plan()->assets.cend(),
                    [&](const auto& value) { return value.id == source.assetId; });
                sources.append(QVariantMap{{"assetId", source.assetId}, {"sourceName", asset == session->plan()->assets.cend() ? source.assetId : asset->sourceName},
                    {"streamIndex", source.probe.streamIndex}, {"mediaType", source.probe.mediaType}, {"sourceSha256", source.probe.sha256},
                    {"probeRevisionId", source.probe.revisionId}, {"sourceMode", "original"},
                    {"rightsStatus", asset == session->plan()->assets.cend() ? QStringLiteral("unknown") : asset->rightsStatus}});
            }
            for (const auto& image : session->plan()->images) {
                const auto imageId = image.value("id").toString();
                sources.append(QVariantMap{{"assetId", imageId}, {"sourceName", image.value("source").toString()},
                    {"mediaType", "image"}, {"sourceSha256", image.value("sha256").toString()},
                    {"sourceMode", "original"}, {"rightsStatus", image.value("rightsStatus").toString()}});
            }
            report.insert("sources", sources);
            report.insert("deliveryReview", prepared->deliveryReview);
            report.insert("deliveryScope", prepared->scope);
            report.insert("provenanceNotice", QStringLiteral("随成片保存的 JSON 记录包含版本修订、来源摘要、所用原素材和登记的授权状态；授权状态沿用作品登记，不由导出推断。"));
            report.insert("workerReady", true);
            prepared->report = report;
            outcome->prepared = prepared; outcome->success = !cancelled->load();
            if (!outcome->success) outcome->error = QStringLiteral("成片预检已取消。 ");
        } catch (...) { outcome->error = QStringLiteral("成片预检异常，未开始导出；原件和剪辑版本保持不变。 "); }
    });
    connect(m_thread, &QThread::finished, this, &SequenceExportController::finish);
    m_status = "checking"; m_progress = 0; m_message = QStringLiteral("正在封存并核验原素材、完整时间线和输出限制…");
    m_thread->start(); emit changed(); return true;
}

bool SequenceExportController::confirmLimited(const QString& digest, bool accepted)
{
    if (busy() || m_status != "confirmation_required" || !m_prepared || !accepted || digest.isEmpty()
        || digest != m_prepared->compatibility.value("digest").toString()) return false;
    m_prepared->limitedConfirmed = true;
    m_status = "preview"; m_message = QStringLiteral("有限支持来源已按当前版本与限制确认；请检查完整输出预览并单独勾选确认。 ");
    emit changed(); return true;
}

bool SequenceExportController::canExport() const
{
    return !busy() && m_status == "preview" && m_prepared && m_acknowledged
        && (!m_prepared->requiresLimitedConfirmation || m_prepared->limitedConfirmed);
}

bool SequenceExportController::canExportAudio() const
{
    return !busy() && m_status == "preview" && m_prepared && m_prepared->scope.value("audio").toBool()
        && (!m_prepared->requiresLimitedConfirmation || m_prepared->limitedConfirmed);
}

void SequenceExportController::setAcknowledged(bool value)
{
    if (busy() || m_status != "preview") return;
    m_acknowledged = value; emit changed();
}

bool SequenceExportController::exportTo(const QUrl& destination)
{
    if (!canExport()) { m_message = QStringLiteral("请先核验全部来源、确认有限支持提示并检查输出规格。 "); emit changed(); return false; }
    if (!destination.isLocalFile()) { m_message = QStringLiteral("成片只能保存到本机普通文件路径。 "); emit changed(); return false; }
    QFileInfo target(destination.toLocalFile());
    const auto extension = sequenceExportContainer(m_prepared->plan.profile);
    if (target.suffix().isEmpty()) target.setFile(destination.toLocalFile() + QLatin1Char('.') + extension);
    const auto directory = QFileInfo(target.absolutePath()).canonicalFilePath();
    const auto manifestPath = QDir(target.absolutePath()).filePath(target.completeBaseName() + QStringLiteral(".sceneforge.json"));
    const QFileInfo manifest(manifestPath);
    if (target.suffix().compare(extension, Qt::CaseInsensitive) != 0 || target.exists() || target.isSymLink() || target.isJunction()
        || directory.isEmpty() || QDir::cleanPath(target.absolutePath()) != QDir::cleanPath(directory)
        || manifest.exists() || manifest.isSymLink() || manifest.isJunction()) {
        m_message = QStringLiteral("请选择已有本机目录中的新 .%1 文件名；成片或同名来源记录均不会覆盖。").arg(extension); emit changed(); return false;
    }
    project::ProjectInfo currentInfo; project::ProjectDraft currentDraft; QString error;
    const auto review = m_projects->deliveryReviewWorkspace(m_baseline, m_prepared->deliveryTarget);
    if (!review.value("current").toBool() || review.value("blocked").toBool()
        || review.value("recordId") != m_prepared->deliveryReview.value("recordId")
        || !m_projects->captureEditSequence(m_baseline, &currentInfo, &currentDraft, &error)
        || !m_prepared->session->matchesContext(currentInfo, currentDraft)) {
        m_status = "stale"; m_prepared.reset(); m_acknowledged = false;
        m_message = QStringLiteral("作品、版本或来源在预览后发生变化，请重新核验成片计划。 "); emit changed(); return false;
    }
    if (!m_projects->beginAudioIo()) { m_message = m_projects->errorMessage(); emit changed(); return false; }
    m_cancelled = std::make_shared<std::atomic_bool>(false); m_outcome = std::make_shared<Outcome>();
    const auto prepared = m_prepared; const auto outputPath = target.absoluteFilePath();
    m_thread = QThread::create([this, prepared, outputPath, outcome = m_outcome, workers = m_workers, cancelled = m_cancelled] {
        try {
            outcome->kind = QStringLiteral("mp4");
            const auto update = [this](int percent, const QString& phase) { emit progressRequested(percent, phase); };
            update(2, QStringLiteral("正在复核原件和隔离任务组件…"));
            if (!prepared->session->verifySources(*cancelled, &outcome->error) || cancelled->load()) {
                outcome->cancelled = cancelled->load(); return;
            }
            if (!validateWorkerDirectory(workers.worker, &outcome->error)) return;
            QByteArray requestBytes;
            if (!encodeSequenceExportRequest(prepared->request, &requestBytes, &outcome->error)) return;
            platform::MediaTemporaryDirectory directory("sequence-export");
            if (!directory.isValid()) { outcome->error = QStringLiteral("无法建立带锁的成片任务目录。 "); return; }
            QFile requestFile(directory.filePath("request.json"));
            if (!requestFile.open(QIODevice::WriteOnly | QIODevice::NewOnly)
                || requestFile.write(requestBytes) != requestBytes.size() || !requestFile.flush()) {
                outcome->error = QStringLiteral("无法写入本次成片请求快照。 "); return;
            }
            requestFile.close();

            QProcess child; child.setWorkingDirectory(directory.path());
            child.setProcessEnvironment(isolatedMediaWorkerEnvironment(workers.worker));
            platform::MediaWorkerProcessGuard guard;
            if (!guard.prepare(&child, &outcome->error)) return;
            child.start(QFileInfo(workers.worker).absoluteFilePath(), {requestFile.fileName()});
            child.closeWriteChannel();
            if (!child.waitForStarted(10000)) { outcome->error = QStringLiteral("无法启动隔离成片工作进程，请检查安装。 "); return; }
            QElapsedTimer elapsed; elapsed.start(); QByteArray response, standardError; qint64 reportedFrames = 0;
            QElapsedTimer poll; poll.start();
            while (child.state() != QProcess::NotRunning) {
                if (cancelled->load()) {
                    child.kill(); child.waitForFinished(5000); outcome->cancelled = true;
                    outcome->error = QStringLiteral("成片导出已取消；未发布不完整文件。 "); return;
                }
                if (elapsed.elapsed() >= maximumExportMilliseconds) {
                    child.kill(); child.waitForFinished(5000); outcome->error = QStringLiteral("成片导出超过 12 小时运行上限，未发布部分文件。 "); return;
                }
                child.waitForFinished(50);
                response += child.readAllStandardOutput(); standardError += child.readAllStandardError();
                if (response.size() > 32768 || standardError.size() > 65536) {
                    child.kill(); child.waitForFinished(5000); outcome->error = QStringLiteral("成片工作进程的响应超过上限。 "); return;
                }
                if (poll.elapsed() >= 200) {
                    qint64 progress = reportedFrames;
                    if (readProgress(directory.filePath("progress.json"), prepared->plan.outputFrameCount, reportedFrames, &progress)) {
                        reportedFrames = progress;
                        const int percent = 5 + int((80.0 * double(progress)) / double(prepared->plan.outputFrameCount));
                        update(percent, QStringLiteral("正在渲染并编码第 %1/%2 帧…").arg(progress).arg(prepared->plan.outputFrameCount));
                    }
                    poll.restart();
                }
            }
            response += child.readAllStandardOutput(); standardError += child.readAllStandardError();
            if (cancelled->load()) { outcome->cancelled = true; outcome->error = QStringLiteral("成片导出已取消。 "); return; }
            if (child.exitStatus() != QProcess::NormalExit || child.exitCode() != 0) {
                QJsonParseError parse; const auto doc = QJsonDocument::fromJson(response, &parse);
                const auto object = doc.isObject() ? doc.object() : QJsonObject{};
                const auto workerError = object.value("error").toString();
                outcome->error = workerError.size() <= 4096 && !workerError.isEmpty() ? workerError
                    : QStringLiteral("隔离成片工作进程异常退出；可检查组件后重试。 ");
                return;
            }
            QJsonParseError parse; const auto document = QJsonDocument::fromJson(response, &parse);
            if (parse.error != QJsonParseError::NoError || !document.isObject()) {
                outcome->error = QStringLiteral("成片工作进程没有返回有效回执。 "); return;
            }
            const auto envelope = document.object(); const auto receipt = envelope.value("receipt").toObject();
            qint64 outputBytes = 0; QString outputDigest;
            if (envelope.size() != 3 || envelope["formatVersion"] != QJsonValue(1) || envelope["ok"] != QJsonValue(true)
                || !readWorkerReceipt(receipt, requestBytes, prepared->plan, prepared->request.options.audioChannels,
                    &outputBytes, &outputDigest, &outcome->error)) return;
            update(87, QStringLiteral("成片已封装，正在独立完整解码并核验帧数、声音与 Rec.709 色彩…"));
            qint64 independentlyCounted = 0; QString independentlyHashed;
            const auto filePath = directory.filePath("output.mp4");
            if (!hashFile(filePath, maximumSequenceExportFileBytes, *cancelled, &independentlyCounted, &independentlyHashed, &outcome->error)
                || independentlyCounted != outputBytes || independentlyHashed != outputDigest) {
                if (outcome->error.isEmpty()) outcome->error = QStringLiteral("成片独立摘要与编码回执不符。 ");
                return;
            }
            QVariantMap encodedMedia;
            const auto digestBytes = QByteArray::fromHex(outputDigest.toLatin1());
            if (!verifyEncodedMedia(workers.probe, filePath, digestBytes, outputBytes, prepared->plan,
                prepared->request.options.audioChannels, *cancelled, prepared->request.options.fileMetadata, &encodedMedia, &outcome->error)) return;
            if (!prepared->session->verifySources(*cancelled, &outcome->error) || cancelled->load()) {
                if (cancelled->load()) outcome->cancelled = true;
                return;
            }
            update(96, QStringLiteral("音画、原件和摘要已复核，正在写入来源记录并发布完整文件…"));
            QVariantMap report = prepared->report;
            if (!prepared->scope.value("checkSummary").toBool()) report.remove("deliveryReview");
            report.insert("outputSha256", outputDigest); report.insert("outputBytes", outputBytes);
            report.insert("encodedMedia", encodedMedia); report.insert("container", sequenceExportContainer(prepared->plan.profile));
            report.insert("visibleLabelStatus", prepared->request.options.visibleLabel.isEmpty() ? "optional_omitted" : "rendered_all_frames");
            report.insert("visibleLabelText", prepared->request.options.visibleLabel);
            report.insert("contentCredentialStatus", "not_preserved_by_reencoding");
            report.insert("videoCodec", sequenceExportVideoCodec(prepared->plan.profile));
            report.insert("audioCodec", sequenceExportAudioCodec(prepared->plan.profile));
            report.insert("outputPath", outputPath);
            const auto manifestPath = QFileInfo(outputPath).absolutePath() + QLatin1Char('/')
                + QFileInfo(outputPath).completeBaseName() + QStringLiteral(".sceneforge.json");
            const auto manifest = QJsonObject::fromVariantMap(report);
            const auto manifestBytes = QJsonDocument(manifest).toJson(QJsonDocument::Indented);
            if (!publishManifest(manifestPath, manifest, *cancelled, &outcome->error)) return;
            if (!copyAndPublish(filePath, outputPath, outputBytes, outputDigest, *cancelled, &outcome->error)) {
                removeManifestIfOwned(manifestPath, manifestBytes);
                return;
            }
            report.insert("manifestPath", manifestPath);
            report.insert("published", true);
            outcome->report = report; outcome->output = QUrl::fromLocalFile(outputPath); outcome->success = true;
        } catch (...) { outcome->error = QStringLiteral("成片导出异常，原件与既有输出保持不变。 "); }
    });
    connect(m_thread, &QThread::finished, this, &SequenceExportController::finish);
    m_output = QUrl(); m_progress = 0; m_status = "rendering"; m_message = QStringLiteral("正在准备隔离的成片编码任务…");
    m_thread->start(); emit changed(); return true;
}

bool SequenceExportController::exportSubtitlesTo(const QUrl& destination, const QString& format)
{
    const auto reject = [&](const QString& message) { m_message = message; emit changed(); return false; };
    if (busy() || !m_prepared || (m_status != "preview" && m_status != "completed")) return false;
    if (!destination.isLocalFile() || (format != "srt" && format != "vtt")) return reject(QStringLiteral("请选择本机 SRT/VTT 输出路径。"));
    project::ProjectInfo info; project::ProjectDraft draft; QString error;
    if (!m_projects->captureEditSequence(m_baseline, &info, &draft, &error)
        || !m_prepared->session->matchesContext(info, draft)) return reject(QStringLiteral("字幕或剪辑版本已变化，请重新预检查。"));
    QList<SubtitleCue> cues;
    for (const auto& overlay : m_prepared->deliverySubtitles) for (const auto& cue : overlay.cues)
        cues.append({0, {}, cue.firstSample / 48, (cue.endSample + 47) / 48, cue.text});
    std::stable_sort(cues.begin(), cues.end(), [](const auto& a, const auto& b) { return a.startMilliseconds < b.startMilliseconds; });
    for (qsizetype i = 0; i < cues.size(); ++i) cues[i].index = int(i + 1);
    if (cues.isEmpty()) return reject(QStringLiteral("该剪辑版本没有可交付的已确认字幕。"));
    QByteArray bytes;
    if (!writeSubtitleCues(cues, format, &bytes, &error)) return reject(error);
    QFileInfo target(destination.toLocalFile());
    if (target.suffix().isEmpty()) target.setFile(destination.toLocalFile() + '.' + format);
    if (target.suffix().compare(format, Qt::CaseInsensitive) != 0 || target.exists() || target.isSymLink() || target.isJunction()
        || QFileInfo(target.absolutePath()).canonicalFilePath() != target.absolutePath()) return reject(QStringLiteral("请选择已有目录中的新字幕文件名，不覆盖既有文件。"));
    QTemporaryFile staging(QDir(target.absolutePath()).filePath(".sceneforge-subtitles-XXXXXX"));
    if (!staging.open() || staging.write(bytes) != bytes.size() || !staging.flush()) return reject(QStringLiteral("字幕写入失败，未发布文件。"));
    staging.close();
    if (!staging.rename(target.absoluteFilePath())) return reject(QStringLiteral("字幕发布失败或目标已存在，未覆盖。"));
    staging.setAutoRemove(false);
    m_message = QStringLiteral("已导出当前剪辑时间位置的纯文本字幕：") + target.absoluteFilePath(); emit changed(); return true;
}

bool SequenceExportController::exportAudioTo(const QUrl& destination)
{
    if (!canExportAudio()) { m_message = QStringLiteral("请先完成完整来源核验和有限支持确认，再导出声音。 "); emit changed(); return false; }
    if (!destination.isLocalFile()) { m_message = QStringLiteral("WAV 只能保存到本机普通文件路径。 "); emit changed(); return false; }
    QFileInfo target(destination.toLocalFile());
    if (target.suffix().isEmpty()) target.setFile(destination.toLocalFile() + QStringLiteral(".wav"));
    const auto directory = QFileInfo(target.absolutePath()).canonicalFilePath();
    const auto manifestPath = QDir(target.absolutePath()).filePath(target.completeBaseName() + QStringLiteral(".sceneforge.json"));
    const QFileInfo manifest(manifestPath);
    if (target.suffix().compare("wav", Qt::CaseInsensitive) != 0 || target.exists() || target.isSymLink() || target.isJunction()
        || directory.isEmpty() || QDir::cleanPath(target.absolutePath()) != QDir::cleanPath(directory)
        || manifest.exists() || manifest.isSymLink() || manifest.isJunction()) {
        m_message = QStringLiteral("请选择已有本机目录中的新 .wav 文件名；声音或同名来源记录均不会覆盖。 "); emit changed(); return false;
    }
    project::ProjectInfo currentInfo; project::ProjectDraft currentDraft; QString error;
    const auto review = m_projects->deliveryReviewWorkspace(m_baseline, m_prepared->deliveryTarget);
    if (!review.value("current").toBool() || review.value("blocked").toBool()
        || review.value("recordId") != m_prepared->deliveryReview.value("recordId")
        || !m_projects->captureEditSequence(m_baseline, &currentInfo, &currentDraft, &error)
        || !m_prepared->session->matchesContext(currentInfo, currentDraft)) {
        m_status = "stale"; m_prepared.reset(); m_acknowledged = false;
        m_message = QStringLiteral("作品、版本或来源在核验后发生变化，请重新核验输出计划。 "); emit changed(); return false;
    }
    if (!m_projects->beginAudioIo()) { m_message = m_projects->errorMessage(); emit changed(); return false; }
    m_cancelled = std::make_shared<std::atomic_bool>(false); m_outcome = std::make_shared<Outcome>();
    const auto prepared = m_prepared; const auto outputPath = target.absoluteFilePath();
    m_thread = QThread::create([this, prepared, outputPath, manifestPath, outcome = m_outcome,
        workers = m_workers, cancelled = m_cancelled] {
        try {
            outcome->kind = QStringLiteral("wav");
            const auto update = [this](int percent, const QString& phase) { emit progressRequested(percent, phase); };
            update(2, QStringLiteral("正在复核原件，并建立只读序列混音…"));
            if (!prepared->session->verifySources(*cancelled, &outcome->error) || cancelled->load()) {
                outcome->cancelled = cancelled->load(); return;
            }
            const auto channels = prepared->request.snapshot.sequence.channels;
            const auto expectedPcmBytes = prepared->plan.audioSampleCount * channels * 2;
            if (prepared->plan.audioSampleCount <= 0 || expectedPcmBytes > maximumSequenceExportAudioBytes
                || expectedPcmBytes > std::numeric_limits<quint32>::max() - 36) {
                outcome->error = QStringLiteral("PCM WAV 超过当前 2 GiB／RIFF 文件限制，未创建输出。 "); return;
            }
            SequenceMixSnapshot mix;
            if (!mix.prepare(workers.mix, prepared->session, 0, prepared->plan.audioSampleCount,
                    *cancelled, &outcome->error, maximumOutputValidationMilliseconds, maximumSequenceExportAudioBytes)) return;
            const auto receipt = mix.receipt();
            if (receipt.firstSample != 0 || receipt.sampleCount != prepared->plan.audioSampleCount
                || receipt.byteCount != expectedPcmBytes || mix.format().channels != channels || mix.format().sampleRate != 48000) {
                outcome->error = QStringLiteral("序列混音采样数、声道或 PCM 长度与输出计划不符。 "); return;
            }
            update(72, QStringLiteral("序列混音已完成，正在封装 PCM WAV 并复核来源…"));
            platform::MediaTemporaryDirectory temporaryDirectory("sequence-export");
            if (!temporaryDirectory.isValid()) { outcome->error = QStringLiteral("无法建立带锁的 WAV 输出暂存目录。 "); return; }
            QFile staged(temporaryDirectory.filePath("output.wav.part"));
            if (staged.fileName().isEmpty() || !staged.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
                outcome->error = QStringLiteral("无法建立 WAV 暂存文件。 "); return;
            }
            QByteArray header(44, '\0');
            std::memcpy(header.data(), "RIFF", 4); qToLittleEndian<quint32>(quint32(36 + expectedPcmBytes), header.data() + 4);
            std::memcpy(header.data() + 8, "WAVEfmt ", 8); qToLittleEndian<quint32>(16, header.data() + 16);
            qToLittleEndian<quint16>(1, header.data() + 20); qToLittleEndian<quint16>(quint16(channels), header.data() + 22);
            qToLittleEndian<quint32>(48000, header.data() + 24); qToLittleEndian<quint32>(quint32(48000 * channels * 2), header.data() + 28);
            qToLittleEndian<quint16>(quint16(channels * 2), header.data() + 32); qToLittleEndian<quint16>(16, header.data() + 34);
            std::memcpy(header.data() + 36, "data", 4); qToLittleEndian<quint32>(quint32(expectedPcmBytes), header.data() + 40);
            if (staged.write(header) != header.size()) { outcome->error = QStringLiteral("无法写入 PCM WAV 标头。 "); return; }
            QCryptographicHash outputHash(QCryptographicHash::Sha256); outputHash.addData(header);
            QFile pcm(mix.path());
            if (!pcm.open(QIODevice::ReadOnly) || pcm.size() != expectedPcmBytes) {
                outcome->error = QStringLiteral("实际序列混音 PCM 缺失或长度变化。 "); return;
            }
            qint64 copied = 0;
            while (!pcm.atEnd()) {
                if (cancelled->load()) { outcome->cancelled = true; outcome->error = QStringLiteral("WAV 导出已取消，未发布部分输出。 "); return; }
                const auto block = pcm.read(1024 * 1024);
                if (block.isEmpty() || block.size() > expectedPcmBytes - copied || staged.write(block) != block.size()) {
                    outcome->error = QStringLiteral("WAV 混音数据复制失败，未发布部分输出。 "); return;
                }
                copied += block.size(); outputHash.addData(block);
                if ((copied & ((16LL * 1024 * 1024) - 1)) < block.size()) update(72 + int(20.0 * copied / expectedPcmBytes), QStringLiteral("正在封装 PCM WAV…"));
            }
            pcm.close();
            if (copied != expectedPcmBytes || staged.size() != 44 + expectedPcmBytes || !staged.flush()
                || !mix.verifySources(*cancelled, &outcome->error, maximumOutputValidationMilliseconds)
                || !prepared->session->verifySources(*cancelled, &outcome->error)) {
                if (outcome->error.isEmpty()) outcome->error = QStringLiteral("WAV 输出长度或来源复核不符，未发布。 ");
                return;
            }
            staged.close();
            if (cancelled->load() || !prepared->session->matchesContext(prepared->info, prepared->draft)) {
                outcome->cancelled = cancelled->load(); outcome->error = QStringLiteral("剪辑版本或来源在 WAV 混音期间发生变化，未发布。 "); return;
            }
            const auto digest = QString::fromLatin1(outputHash.result().toHex());
            QVariantMap report = prepared->report;
            report.insert("outputPath", outputPath); report.insert("outputSha256", digest);
            report.insert("outputBytes", 44 + expectedPcmBytes); report.insert("container", "wav");
            report.insert("audioCodec", "pcm_s16le"); report.insert("audioSampleRate", 48000);
            report.insert("audioChannels", channels); report.insert("audioSampleCount", prepared->plan.audioSampleCount);
            report.insert("audioDataBytes", expectedPcmBytes);
            const auto manifestBytes = QJsonDocument(QJsonObject::fromVariantMap(report)).toJson(QJsonDocument::Indented);
            if (!publishManifest(manifestPath, QJsonObject::fromVariantMap(report), *cancelled, &outcome->error)) return;
            if (!copyAndPublish(staged.fileName(), outputPath, 44 + expectedPcmBytes, digest, *cancelled, &outcome->error)) {
                removeManifestIfOwned(manifestPath, manifestBytes); return;
            }
            report.insert("manifestPath", manifestPath); report.insert("published", true);
            outcome->report = report; outcome->output = QUrl::fromLocalFile(outputPath); outcome->success = true;
        } catch (...) { outcome->error = QStringLiteral("WAV 导出异常，原件与既有输出保持不变。 "); }
    });
    connect(m_thread, &QThread::finished, this, &SequenceExportController::finish);
    m_output = QUrl(); m_progress = 0; m_status = "rendering"; m_message = QStringLiteral("正在准备经核验的 PCM WAV 混音输出…");
    m_thread->start(); emit changed(); return true;
}

void SequenceExportController::cancel()
{
    if (!busy() || !m_cancelled) return;
    m_cancelled->store(true); m_message = QStringLiteral("正在停止媒体输出任务并清理暂存文件…"); emit changed();
}

void SequenceExportController::reset()
{
    if (busy()) { cancel(); return; }
    m_prepared.reset(); m_outcome.reset(); m_baseline.clear(); m_report.clear(); m_output = QUrl();
    m_acknowledged = false; m_invalidated = false; m_progress = 0; m_status = "idle"; m_message.clear(); emit changed();
}

void SequenceExportController::contextChanged()
{
    if (m_baseline.isEmpty() || m_invalidated) return;
    project::ProjectInfo info; project::ProjectDraft draft;
    if (m_projects->captureEditSequence(m_baseline, &info, &draft, nullptr)) return;
    m_invalidated = true; m_prepared.reset(); m_acknowledged = false; m_report.clear();
    if (busy()) cancel();
    else { m_status = "stale"; m_message = QStringLiteral("作品或剪辑版本已变化，旧成片预览已清除。 "); emit changed(); }
}

void SequenceExportController::finish()
{
    const bool preparing = m_status == "checking";
    m_thread->deleteLater(); m_thread = nullptr; m_projects->endAudioIo();
    if (m_invalidated) {
        m_prepared.reset(); m_acknowledged = false; m_status = "stale";
        m_message = QStringLiteral("作品已变化，成片预览或任务结果已丢弃。 ");
    } else if (m_outcome->success && preparing && m_outcome->prepared) {
        m_prepared = m_outcome->prepared; m_report = m_prepared->report; m_progress = 100;
        m_acknowledged = false;
        if (m_prepared->requiresLimitedConfirmation) {
            m_status = "confirmation_required";
            m_message = QStringLiteral("输出规格已准备。有限支持来源需要先逐项查看并确认限制。 ");
        } else {
            m_status = "preview";
            m_message = QStringLiteral("原素材、音画范围和输出规格已核验；检查质量影响与授权状态后再确认导出。 ");
        }
    } else if (m_outcome->success) {
        m_report = m_outcome->report; m_output = m_outcome->output; m_progress = 100;
        m_status = "completed";
        m_message = m_outcome->kind == "wav" ? QStringLiteral("PCM WAV 混音已校验并安全发布；来源、授权登记状态和摘要记录已保存。 ")
            : QStringLiteral("成片已独立完整解码复核并安全发布；来源、授权登记状态和摘要记录已保存。 ");
    } else if (m_outcome->cancelled || (m_cancelled && m_cancelled->load())) {
        m_status = "cancelled"; m_acknowledged = false;
        m_message = m_outcome->error.isEmpty() ? QStringLiteral("成片任务已取消，未发布部分输出。 ") : m_outcome->error;
    } else {
        m_status = "failed"; m_acknowledged = false;
        m_message = m_outcome->error.isEmpty() ? QStringLiteral("成片任务未完成，未发布部分输出。 ") : m_outcome->error;
    }
    emit changed();
}

} // namespace sceneforge::media
