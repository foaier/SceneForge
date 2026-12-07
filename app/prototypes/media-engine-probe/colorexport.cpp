#include "colorexport.h"
#include "probechecks.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <atomic>
#include <chrono>
#include <iostream>
#include <string_view>
#include <thread>
#include <tuple>

namespace sceneforge::probe {
namespace {
struct ExportState {
    std::atomic_bool failed{false};
    std::atomic_int frames{0};
};

void recordFailure(mlt_properties, void *context, mlt_event_data)
{
    static_cast<ExportState *>(context)->failed.store(true);
}

void recordFrame(mlt_properties, void *context, mlt_event_data)
{
    static_cast<ExportState *>(context)->frames.fetch_add(1);
}

struct StopConsumer {
    Mlt::Consumer &consumer;
    ~StopConsumer() { consumer.stop(); }
};

void verifyProgressive(Mlt::Profile &settings, const QByteArray &path)
{
    // 独立解码完整源后才允许跳过旧去隔行滤镜，不通过强制逐行标记掩盖隔行素材。
    Mlt::Producer source(settings, "avformat", path.constData());
    require(source.is_valid() && source.get_length() == 18, "progressive inspection source missing");
    source.set("audio_index", -1);
    for (int position = 0; position < 18; ++position) {
        auto frame = frameAt(source, position);
        int width = 640;
        int height = 360;
        auto format = mlt_image_yuv420p10;
        require(frame->get_image(format, width, height) && format == mlt_image_yuv420p10
                    && width == 640 && height == 360 && frame->get_int("progressive") == 1,
                "progressive-only color path rejects unsupported or interlaced input");
    }
}

void detachLegacyDeinterlacer(Mlt::Producer &source)
{
    bool detached = false;
    for (int index = source.filter_count() - 1; index >= 0; --index) {
        std::unique_ptr<Mlt::Filter> filter(source.filter(index));
        require(filter && filter->is_valid(), "loader filter inspection failed");
        const auto *service = filter->get("mlt_service");
        if (service && std::string_view(service) == "avdeinterlace") {
            require(filter->get_int("_loader") == 1 && source.detach(*filter) == 0,
                    "legacy loader deinterlacer detach failed");
            detached = true;
        }
    }
    require(detached, "pinned loader has no expected legacy deinterlacer; reevaluate the path");
}
} // 匿名命名空间

void runColorExport(const std::string &scenario, const std::string &destination)
{
    const bool defaultLoader = scenario.ends_with("_default");
    const auto base = defaultLoader ? scenario.substr(0, scenario.size() - 8) : scenario;
    require(base == "export_color_sdr" || base == "export_color_pq" || base == "export_color_hlg",
            "unknown color export scenario");
    const bool sdr = base == "export_color_sdr";
    const int transfer = sdr ? 1 : (base == "export_color_pq" ? 16 : 18);
    const int primaries = sdr ? 1 : 9;
    const int matrix = sdr ? 709 : 2020;
    const QFileInfo output(QString::fromUtf8(destination));
    require(!output.exists(), "color export refuses to overwrite an existing path");
    auto settings = profile();
    settings.set_colorspace(matrix);
    const auto firstPath = output.dir().filePath(QStringLiteral("input-0.mkv")).toUtf8();
    const auto secondPath = output.dir().filePath(QStringLiteral("input-1.mkv")).toUtf8();
    if (!defaultLoader) {
        verifyProgressive(settings, firstPath);
        verifyProgressive(settings, secondPath);
    }
    Mlt::Producer first(settings, "loader", firstPath.constData());
    Mlt::Producer second(settings, "loader", secondPath.constData());
    require(first.is_valid() && second.is_valid() && first.get_length() == 18 && second.get_length() == 18,
            "color export requires two complete 18-frame sources");
    first.set("audio_index", -1);
    second.set("audio_index", -1);
    if (!defaultLoader) {
        detachLegacyDeinterlacer(first);
        detachLegacyDeinterlacer(second);
    }
    Mlt::Playlist sequence(settings);
    sequence.set("hide", 2);
    require(sequence.append(first, 2, 8) == 0 && sequence.append(second, 7, 13) == 0,
            "color export trim assembly failed");
    Mlt::Tractor graph(settings);
    require(graph.set_track(sequence, 0) == 0, "color export graph failed");
    graph.set_in_and_out(0, 13);
    graph.set("eof", "pause");
    for (const auto &[label, producer, position] : {
             std::tuple{"source", static_cast<Mlt::Producer *>(&first), 2},
             std::tuple{"playlist", static_cast<Mlt::Producer *>(&sequence), 0},
             std::tuple{"tractor", static_cast<Mlt::Producer *>(&graph), 0}}) {
        auto frame = frameAt(*producer, position);
        int width = 640;
        int height = 360;
        auto format = mlt_image_yuv420p10;
        const auto *pixels = frame->get_image(format, width, height);
        require(pixels && format == mlt_image_yuv420p10 && width == 640 && height == 360,
                std::string("ten-bit stage format changed: ") + label);
        QFile dump(output.dir().filePath(QString::fromUtf8(label) + QStringLiteral(".yuv")));
        require(dump.open(QIODevice::WriteOnly | QIODevice::NewOnly)
                    && dump.write(reinterpret_cast<const char *>(pixels), 640 * 360 * 3) == 640 * 360 * 3,
                "stage dump failed");
    }
    require(graph.seek(0) == 0, "color export rewind failed");
    ExportState state;
    Mlt::Consumer consumer(settings, "avformat", destination.c_str());
    require(consumer.is_valid(), "color export consumer unavailable");
    consumer.set("f", "matroska");
    consumer.set("vcodec", "ffv1");
    consumer.set("pix_fmt", "yuv420p10le");
    // 同时约束内部取帧与编码像素格式；编码标签本身无法证明中间没有降为八位。
    consumer.set("mlt_image_format", "yuv420p10");
    consumer.set("color_range", "tv");
    consumer.set("colorspace", matrix);
    consumer.set("color_trc", transfer);
    consumer.set("color_primaries", primaries);
    consumer.set("threads", 1);
    consumer.set("an", 1);
    consumer.set("real_time", -1);
    consumer.set("terminate_on_pause", 1);
    std::unique_ptr<Mlt::Event> failure(consumer.listen("consumer-fatal-error", &state, recordFailure));
    std::unique_ptr<Mlt::Event> progress(consumer.listen("consumer-frame-show", &state, recordFrame));
    require(failure && failure->is_valid() && progress && progress->is_valid(), "color export events unavailable");
    StopConsumer cleanup{consumer};
    require(consumer.connect(graph) == 0 && consumer.start() == 0, "color export failed to start");
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    while (!consumer.is_stopped() && !state.failed.load()) {
        require(std::chrono::steady_clock::now() < deadline, "color export timed out");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    consumer.stop();
    require(!state.failed.load() && consumer.is_stopped() && state.frames.load() == 14,
            "color export did not complete all frames");
    // 消费端设置标签不是验收结论，Python 必须独立核对完整 Y/U/V、时间与实际标签。
    const QJsonObject report{{QStringLiteral("scenario"), QString::fromStdString(scenario)},
        {QStringLiteral("defaultLoader"), defaultLoader},
        {QStringLiteral("framesObserved"), state.frames.load()}, {QStringLiteral("matrix"), matrix},
        {QStringLiteral("transfer"), transfer}, {QStringLiteral("primaries"), primaries}};
    std::cout << "COLOR_EXPORT_RESULT " << QJsonDocument(report).toJson(QJsonDocument::Compact).toStdString() << '\n';
}

} // 命名空间 sceneforge::probe
