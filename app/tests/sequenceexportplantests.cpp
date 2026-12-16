#include "../src/media/sequenceexportplan.h"
#include "../src/media/sequenceexportprogress.h"
#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QUuid>
#include <chrono>
#include <future>
#include <iostream>
#include <source_location>
#include <stdexcept>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

using namespace sceneforge;
namespace {
void require(bool condition, const QString& message, std::source_location location = std::source_location::current())
{
    if (!condition) throw std::runtime_error((QString::number(location.line()) + ": " + message).toStdString());
}
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
void progressPublication()
{
    QTemporaryDir directory;
    require(directory.isValid(), "progress fixture directory");
    const auto path = directory.filePath("progress.json");
    std::atomic_bool cancelled{false};
    require(media::writeSequenceExportProgress(path, 0, 25, cancelled), "initial progress");
#ifdef Q_OS_WIN
    const auto openReader = [&] {
        return CreateFileW(reinterpret_cast<LPCWSTR>(path.utf16()), GENERIC_READ,
            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    };
    HANDLE reader = openReader();
    require(reader != INVALID_HANDLE_VALUE, "concurrent Windows progress reader");
    auto writer = std::async(std::launch::async, [&] {
        return media::writeSequenceExportProgress(path, 8, 25, cancelled);
    });
    const bool retried = writer.wait_for(std::chrono::milliseconds(40)) != std::future_status::ready;
    CloseHandle(reader);
    require(writer.get() && retried, "transient reader lock aborted progress publication");
    reader = openReader();
    require(reader != INVALID_HANDLE_VALUE, "persistent progress lock");
    const bool persistentAccepted = media::writeSequenceExportProgress(path, 16, 25, cancelled);
    CloseHandle(reader);
    require(!persistentAccepted, "persistent replacement failure was silently accepted");
    QFile retained(path);
    require(retained.open(QIODevice::ReadOnly), "retained progress after blocked replacement");
    require(QJsonDocument::fromJson(retained.readAll()).object()["done"].toInt() == 8,
        "failed replacement damaged the previous atomic progress");
    retained.close();
#endif
    cancelled.store(true);
    require(!media::writeSequenceExportProgress(path, 25, 25, cancelled), "cancelled progress was written");
    cancelled.store(false);
    require(!media::writeSequenceExportProgress(directory.filePath("missing/progress.json"), 1, 25, cancelled),
        "persistent filesystem error was ignored");
}
project::EditSequenceDraft sequence(int width = 1920, int height = 1080, media::FrameRate rate = {25, 1})
{
    project::EditSequenceDraft result;
    result.sequenceId = id(); result.versionId = id(); result.revisionId = id(); result.episodeId = id();
    result.name = QStringLiteral("导出计划样例"); result.language = QStringLiteral("中文");
    result.frameRate = rate; result.width = width; result.height = height;
    project::SequenceVideoClip clip; clip.id = id(); clip.source = {id(), QString(64, 'a'), id(), 0};
    clip.sourceRate = rate; clip.sourceFrameCount = 200; clip.sourceIn = 10; clip.sourceOut = 110; clip.startFrame = 0;
    result.videoTracks = {{id(), QStringLiteral("画面"), true, {clip}}};
    result.audioTracks = {{id(), QStringLiteral("声音"), false, {}}};
    return result;
}
void plans()
{
    QString error; media::SequenceExportPlan plan; auto s = sequence();
    media::SequenceExportOptions options; options.maximumDimension = 720; options.frameRate = {30000, 1001}; options.audioChannels = 1;
    require(media::makeSequenceExportPlan(s, options, &plan, &error), error);
    require(plan.renderSize == QSize(720, 405) && plan.encodedSize == QSize(720, 406), "odd scale padding keeps a legal H.264 frame");
    require(plan.sourceFrameCount == 100 && plan.outputFrameCount == 120, "rational rate conversion covers the full source duration");
    require(plan.audioSampleCount == 192000 && plan.audioBytes == 1536000, "source audio staging retains the original stereo mix before mono encoding");
    require(plan.sourceAudioChannels == 2 && plan.outputAudioChannels == 1, "source and output channels remain separately reported");
    require(media::sequenceExportSourceFrame(plan, s.frameRate, 0) == 0
        && media::sequenceExportSourceFrame(plan, s.frameRate, 1) == 0
        && media::sequenceExportSourceFrame(plan, s.frameRate, 119) == 99, "frame conversion uses integer rational mapping");
    require(!plan.notices.isEmpty(), "format and quality changes are reported before export");

    options.maximumDimension = 3840; options.frameRate = {24000, 1001}; options.audioChannels = 2;
    require(media::makeSequenceExportPlan(sequence(1080, 1920, {24000, 1001}), options, &plan, &error), error);
    require(plan.renderSize == QSize(1080, 1920) && plan.encodedSize == QSize(1080, 1920)
        && plan.outputFrameCount == plan.sourceFrameCount, "portrait native resolution and rate are retained");

    options.videoBitrate = 50000001;
    require(!media::makeSequenceExportPlan(s, options, &plan, &error), "reject out-of-range bitrate");
    options.videoBitrate = 8000000; options.frameRate = {120, 1};
    require(!media::makeSequenceExportPlan(s, options, &plan, &error), "reject unsupported output frame rate");
    options.frameRate = s.frameRate; options.audioChannels = 0;
    require(!media::makeSequenceExportPlan(s, options, &plan, &error), "reject invalid output channel count");
    options.audioChannels = 2; auto empty = sequence(); empty.videoTracks[0].clips.clear();
    require(!media::makeSequenceExportPlan(empty, options, &plan, &error), "reject empty sequence");
    for (const auto& profile : {QStringLiteral("prores_422_hq"), QStringLiteral("dnxhr_hqx")}) {
        options.profile = profile; options.maximumDimension = 3840;
        for (const auto& size : {QSize(3840, 2160), QSize(2160, 3840), QSize(2160, 2160)}) {
            require(media::makeSequenceExportPlan(sequence(size.width(), size.height()), options, &plan, &error), error);
            const auto view = media::sequenceExportPlanView(plan, {25, 1});
            require(plan.encodedSize == size && view.value("container") == "mov"
                && view.value("audioCodec") == "PCM 24-bit" && plan.notices.join('\n').contains("8 GiB"),
                "Master plan lost exact dimensions, PCM or capacity limits");
        }
    }
    options.profile = "unknown";
    require(!media::makeSequenceExportPlan(s, options, &plan, &error), "Unknown master profile was accepted");
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    try { plans(); progressPublication(); std::cout << "PASS bounded MP4 planning and atomic progress under transient/persistent reader locks\n"; return 0; }
    catch (const std::exception& exception) { std::cerr << exception.what() << '\n'; return 1; }
}
