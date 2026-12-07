#include "fractionalexport.h"
#include "rationalwaveproducer.h"
#include "rationalsilenceproducer.h"
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <chrono>
#include <iostream>
#include <thread>

namespace sceneforge::probe {
namespace {
struct Events {
    std::atomic_bool failed = false;
    std::atomic_int frames = 0;
};
struct StopConsumer {
    Mlt::Consumer &consumer;
    ~StopConsumer() { consumer.stop(); }
};
} // 匿名命名空间

void runFractionalExport(const std::string &scenario, const std::string &destination)
{
    int rate = 0, start = 0;
    if (scenario == "export_fractional_24000") { rate = 24000; start = 9180; }
    if (scenario == "export_fractional_30000") { rate = 30000; start = 13445; }
    if (scenario == "export_fractional_60000") { rate = 60000; start = 26899; }
    require(rate > 0, "unknown fractional export scenario");
    require(!QFileInfo::exists(QString::fromStdString(destination)), "fractional export refuses existing output");
    constexpr int count = 73;
    const int end = start + count;
    auto settings = profile(rate, 1001);
    const FrameSampleClock clock(rate, 1001, 48000);
    auto silence = std::make_shared<RationalSilenceSource>(clock);
    auto silenceTrack = rationalSilenceProducer(settings, silence);
    silenceTrack->set("length", end);
    silenceTrack->set("hide", 1);
    require(silenceTrack->set_in_and_out(0, end - 1) == 0, "fractional silence range invalid");
    auto dialogue = std::make_shared<RationalWaveSource>(QStringLiteral("fixtures/dialogue-460s.wav"), clock, 0);
    auto music = std::make_shared<RationalWaveSource>(QStringLiteral("fixtures/music-460s.wav"), clock, 3);
    require(media::probeWaveAudio(dialogue->path, &dialogue->format, &dialogue->error)
                && media::probeWaveAudio(music->path, &music->format, &music->error), "fractional PCM inputs invalid");
    auto firstAudio = rationalWaveProducer(settings, dialogue);
    auto secondAudio = rationalWaveProducer(settings, music);
    firstAudio->set("length", end);
    secondAudio->set("length", end - 3);
    require(firstAudio->set_in_and_out(0, end - 1) == 0
                && secondAudio->set_in_and_out(0, end - 4) == 0, "fractional PCM active ranges invalid");
    Mlt::Playlist firstTrack(settings), secondTrack(settings), video(settings);
    require(firstTrack.append(*firstAudio, 0, start + 28) == 0 && firstTrack.blank(3) == 0
                && firstTrack.append(*firstAudio, start + 33, end - 1) == 0
                && secondTrack.blank(2) == 0 && secondTrack.append(*secondAudio, 0, start + 25) == 0
                && secondTrack.blank(3) == 0 && secondTrack.append(*secondAudio, start + 30, end - 4) == 0,
            "fractional sound tracks failed");
    firstTrack.set("hide", 1);
    secondTrack.set("hide", 1);
    const auto prefix = "fixtures/clock-markers-" + std::to_string(rate);
    Mlt::Producer firstVideo(settings, "loader", (prefix + "-0.mkv").c_str());
    Mlt::Producer secondVideo(settings, "loader", (prefix + "-1.mkv").c_str());
    require(firstVideo.is_valid() && secondVideo.is_valid() && firstVideo.get_length() == 90
                && secondVideo.get_length() == 90, "fractional video inputs invalid");
    firstVideo.set("audio_index", -1);
    secondVideo.set("audio_index", -1);
    require(video.blank(start - 1) == 0 && video.append(firstVideo, 10, 38) == 0
                && video.blank(3) == 0 && video.append(secondVideo, 20, 59) == 0,
            "fractional video sequence failed");
    video.set("hide", 2);
    Mlt::Producer background(settings, "loader", "colour:#000000");
    // colour 的默认长度有限；先扩展来源，再设置远端裁剪，否则空白会退回测试画面。
    background.set("length", end);
    require(background.is_valid() && background.set_in_and_out(0, end - 1) == 0,
            "fractional export background invalid");
    require(background.get_length() == end && background.get_out() == end - 1,
            "fractional background did not cover the full sequence");
    Mlt::Tractor graph(settings);
    require(graph.set_track(background, 0) == 0 && graph.set_track(video, 1) == 0
                && graph.set_track(*silenceTrack, 2) == 0
                && graph.set_track(firstTrack, 3) == 0 && graph.set_track(secondTrack, 4) == 0,
            "fractional export graph failed");
    for (int track : {3, 4}) {
        Mlt::Transition mix(settings, "mix");
        require(mix.is_valid(), "fractional audio mixer unavailable");
        mix.set("sum", 1);
        mix.set("start", 1.0);
        mix.set("always_active", 1);
        graph.plant_transition(mix, 2, track);
    }
    // 裁剪位于原生浮点采样首次偏离附近，输出从零计时但保留绝对采样相位。
    require(graph.set_in_and_out(start, end - 1) == 0 && graph.seek(0) == 0,
            "fractional output trim failed");
    graph.set("eof", "pause");
    Events events;
    Mlt::Consumer consumer(settings, "avformat", destination.c_str());
    require(consumer.is_valid(), "fractional export consumer unavailable");
    consumer.set("f", "matroska");
    consumer.set("vcodec", "ffv1");
    consumer.set("pix_fmt", "yuv420p");
    consumer.set("threads", 1);
    consumer.set("acodec", "pcm_s16le");
    consumer.set("ar", 48000);
    consumer.set("ac", 2);
    consumer.set("real_time", -1);
    consumer.set("terminate_on_pause", 1);
    std::unique_ptr<Mlt::Event> failure(consumer.listen("consumer-fatal-error", &events,
        [](mlt_properties, void *context, mlt_event_data) { static_cast<Events *>(context)->failed = true; }));
    std::unique_ptr<Mlt::Event> progress(consumer.listen("consumer-frame-show", &events,
        [](mlt_properties, void *context, mlt_event_data) { ++static_cast<Events *>(context)->frames; }));
    require(failure && failure->is_valid() && progress && progress->is_valid(), "fractional export events unavailable");
    StopConsumer cleanup{consumer};
    require(consumer.connect(graph) == 0 && consumer.start() == 0, "fractional export did not start");
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    while (!consumer.is_stopped()) {
        if (events.failed || dialogue->failed || music->failed || silence->failed) break;
        require(std::chrono::steady_clock::now() < deadline, "fractional export timed out");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    consumer.stop();
    require(!events.failed && !dialogue->failed && !music->failed && !silence->failed
                && dialogue->error.isEmpty() && music->error.isEmpty(),
            "fractional export failed: " + (dialogue->error + music->error).toStdString());
    require(consumer.is_stopped() && events.frames == count, "fractional export did not render the exact range");
    const QJsonObject result{{"rateNumerator", rate}, {"rateDenominator", 1001}, {"startFrame", start},
        {"endFrame", end}, {"framesObserved", events.frames.load()},
        {"expectedSampleFrames", qint64(clock.sampleBoundary(end) - clock.sampleBoundary(start))}};
    std::cout << "FRACTIONAL_RESULT " << QJsonDocument(result).toJson(QJsonDocument::Compact).toStdString() << '\n';
}

} // 命名空间 sceneforge::probe
