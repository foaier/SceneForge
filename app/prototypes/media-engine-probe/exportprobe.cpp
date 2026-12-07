#include "exportprobe.h"
#include "exportaudio.h"
#include "probechecks.h"
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>

namespace sceneforge::probe {
namespace {
struct ExportEvents {
    std::atomic_bool failed{false};
    std::atomic_int frames{0};
};

void recordFailure(mlt_properties, void *context, mlt_event_data)
{
    static_cast<ExportEvents *>(context)->failed.store(true);
}

void recordFrame(mlt_properties, void *context, mlt_event_data)
{
    static_cast<ExportEvents *>(context)->frames.fetch_add(1);
}

struct StopConsumer {
    Mlt::Consumer &consumer;
    ~StopConsumer() { consumer.stop(); }
};
} // 匿名命名空间

void runExportProbe(const std::string &scenario, const std::string &destination)
{
    const bool withAudio = scenario.starts_with("export_av_");
    const bool cancel = scenario == "export_cancel" || scenario == "export_av_cancel";
    const bool expectFailure = scenario == "export_failure" || scenario == "export_av_failure";
    const bool expectSourceFailure = scenario == "export_av_source_failure";
    require(cancel || expectFailure || expectSourceFailure || scenario == "export_success" || scenario == "export_av_success",
            "unknown export scenario");
    require(!QFileInfo::exists(QString::fromUtf8(destination)), "export probe refuses to overwrite a file");
    auto settings = profile();
    Mlt::Producer first(settings, "loader", "fixtures/定位标记 0.mkv");
    Mlt::Producer second(settings, "loader", "fixtures/定位标记 1.mkv");
    require(first.is_valid() && second.is_valid() && first.get_length() == 75 && second.get_length() == 75,
            "export frame-identity fixtures missing");
    first.set("audio_index", -1);
    second.set("audio_index", -1);
    Mlt::Playlist sequence(settings);
    sequence.set("hide", 2);
    const int repeats = cancel ? 100 : 1;
    for (int cycle = 0; cycle < repeats; ++cycle)
        require(sequence.append(first, 10, 29) == 0 && sequence.blank(4) == 0
                    && sequence.append(second, 20, 34) == 0, "export sequence assembly failed");
    const int length = 40 * repeats;
    // loader 为背景补齐格式转换。图顶层的转换回调会在读取画面时被所选画面
    // 覆盖，故空白画面的来源本身也必须可转换，不能仅给最终图附加滤镜。
    Mlt::Producer background(settings, "loader", "colour:#000000");
    require(background.is_valid(), "normalized export background unavailable");
    background.set_in_and_out(0, length - 1);
    Mlt::Tractor graph(settings);
    require(graph.set_track(background, 0) == 0 && graph.set_track(sequence, 1) == 0, "export graph failed");
    const auto unavailablePath = expectSourceFailure
        ? QString::fromStdString(destination) + QStringLiteral(".missing-source.wav") : QString{};
    require(unavailablePath.isEmpty() || !QFileInfo::exists(unavailablePath), "failure fixture path already exists");
    const auto audio = withAudio ? std::make_unique<ExportAudio>(settings, graph, repeats, unavailablePath) : nullptr;
    graph.set_in_and_out(0, length - 1);
    graph.set("eof", "pause");
    ExportEvents events;
    Mlt::Consumer consumer(settings, "avformat", destination.c_str());
    require(consumer.is_valid(), "avformat export consumer unavailable");
    consumer.set("f", "matroska");
    consumer.set("vcodec", "ffv1");
    consumer.set("pix_fmt", "yuv420p");
    consumer.set("threads", 1);
    consumer.set("an", withAudio ? 0 : 1);
    if (withAudio) {
        consumer.set("acodec", "pcm_s16le");
        consumer.set("ar", 48000);
        consumer.set("ac", 2);
    }
    consumer.set("real_time", -1);
    consumer.set("terminate_on_pause", 1);
    std::unique_ptr<Mlt::Event> failure(consumer.listen("consumer-fatal-error", &events, recordFailure));
    std::unique_ptr<Mlt::Event> progress(consumer.listen("consumer-frame-show", &events, recordFrame));
    require(failure && failure->is_valid() && progress && progress->is_valid(), "export event registration failed");
    StopConsumer cleanup{consumer};
    require(consumer.connect(graph) == 0 && consumer.start() == 0, "export consumer did not start");
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    bool cancelled = false;
    while (!consumer.is_stopped()) {
        if (events.failed.load() || (audio && audio->failed())) break;
        if (cancel && events.frames.load() >= 3) {
            cancelled = true;
            break;
        }
        require(std::chrono::steady_clock::now() < deadline, "export consumer did not finish within the prototype limit");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    consumer.stop();
    const bool sourceFailed = audio && audio->failed();
    if (expectSourceFailure)
        require(sourceFailed && audio->dialogueFramesRead() == 10,
                "source read failure was not exercised after ten real PCM frames");
    else if (audio) audio->verifySources();
    require(consumer.is_stopped(), "export worker still active after stop");
    require(events.failed.load() == expectFailure, "export failure event does not match expected outcome");
    if (cancel) require(cancelled && events.frames.load() >= 3 && events.frames.load() < length,
                        "export cancellation was not exercised during actual rendering");
    else if (!expectFailure && !expectSourceFailure)
        require(events.frames.load() >= length, "export stopped before the full sequence");
    // 编码器停止不等于成品有效；调用方仍须独立解码验证，才可发布暂存结果。
    const QJsonObject result{{QStringLiteral("scenario"), QString::fromStdString(scenario)},
        {QStringLiteral("failed"), events.failed.load() || sourceFailed}, {QStringLiteral("cancelled"), cancelled},
        {QStringLiteral("framesObserved"), events.frames.load()}, {QStringLiteral("plannedFrames"), length},
        {QStringLiteral("withAudio"), withAudio}, {QStringLiteral("sourceFailed"), sourceFailed},
        {QStringLiteral("dialogueFramesRead"), audio ? audio->dialogueFramesRead() : 0}};
    std::cout << "EXPORT_RESULT " << QJsonDocument(result).toJson(QJsonDocument::Compact).toStdString() << '\n';
}

} // 命名空间 sceneforge::probe
