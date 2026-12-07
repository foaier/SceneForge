#include "compressedaudiodecode.h"
#include "rationalwaveproducer.h"

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <cstring>
#include <iostream>
#include <numeric>
#include <random>

namespace {
using namespace sceneforge::probe;

void writeNew(const QString &path, const QByteArray &data)
{
    QFile file(path);
    require(file.open(QIODevice::WriteOnly | QIODevice::NewOnly)
                && file.write(data) == data.size() && file.flush(), "write new probe output failed");
}

void render(const QString &wave, const QString &destination, int numerator, const QString &order)
{
    require(numerator == 24000 || numerator == 30000 || numerator == 60000, "unsupported probe frame rate");
    require(order == "sequential" || order == "shuffled", "unknown audio probe order");
    auto settings = profile(numerator, 1001);
    const FrameSampleClock clock(numerator, 1001, 48000);
    constexpr int firstStart = 3;
    constexpr int secondStart = 8;
    constexpr int last = 79;
    auto first = std::make_shared<RationalWaveSource>(wave, clock, firstStart);
    auto second = std::make_shared<RationalWaveSource>(wave, clock, secondStart);
    require(sceneforge::media::probeWaveAudio(wave, &first->format, &first->error), "normalized wave invalid");
    second->format = first->format;
    // 非整帧的源采样裁剪与两个不同的时间线相位，避免周期对齐掩盖一采样偏移。
    first->sourceSampleIn = 1237;
    second->sourceSampleIn = 96017;
    auto a = rationalWaveProducer(settings, first);
    auto b = rationalWaveProducer(settings, second);
    a->set("length", last - firstStart + 1);
    b->set("length", last - secondStart + 1);
    a->set_in_and_out(0, last - firstStart);
    b->set_in_and_out(0, last - secondStart);
    Mlt::Playlist one(settings), two(settings);
    require(one.blank(firstStart - 1) == 0 && one.append(*a, 0, last - firstStart) == 0
                && two.blank(secondStart - 1) == 0 && two.append(*b, 0, last - secondStart) == 0,
            "compressed audio playlists failed");
    Mlt::Tractor graph(settings);
    require(graph.set_track(one, 0) == 0 && graph.set_track(two, 1) == 0, "compressed audio tracks failed");
    Mlt::Transition mix(settings, "mix");
    require(mix.is_valid(), "compressed audio mixer missing");
    mix.set("sum", 1);
    mix.set("start", 1.0);
    mix.set("always_active", 1);
    graph.plant_transition(mix, 0, 1);
    // 只读有声音的区间。无声帧另由 rational silence 原型验证。
    std::vector<int> positions(last - firstStart + 1);
    std::iota(positions.begin(), positions.end(), firstStart);
    if (order == "shuffled") {
        const auto repeated = positions;
        positions.insert(positions.end(), repeated.begin(), repeated.end());
        std::mt19937 generator(50052);
        std::shuffle(positions.begin(), positions.end(), generator);
    }
    QByteArray pcm;
    QJsonArray frames;
    for (const int position : positions) {
        auto frame = frameAt(graph, position);
        auto format = mlt_audio_f32le;
        int frequency = 48000, channels = 2;
        const auto expected = clock.sampleBoundary(position + 1) - clock.sampleBoundary(position);
        int count = static_cast<int>(expected);
        const auto *values = static_cast<const float *>(frame->get_audio(format, frequency, channels, count));
        require(first->error.isEmpty() && second->error.isEmpty(), "normalized source read failed");
        require(values && format == mlt_audio_f32le && frequency == 48000 && channels == 2 && count == expected,
                "compressed graph sample format/count differs");
        pcm.append(reinterpret_cast<const char *>(values), count * 8);
        frames.append(QJsonObject{{"frame", position}, {"firstSample", clock.sampleBoundary(position)}, {"count", count}});
    }
    writeNew(destination, pcm);
    writeNew(destination + ".json", QJsonDocument(QJsonObject{{"rateNumerator", numerator},
        {"rateDenominator", 1001}, {"firstTrackIn", first->sourceSampleIn}, {"secondTrackIn", second->sourceSampleIn},
        {"frames", frames}, {"order", order}, {"format", "f32le stereo 48000"}}).toJson());
}

} // 匿名命名空间

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    const auto args = application.arguments();
    try {
        require(args.size() >= 4, "compressed probe arguments missing");
        if (args[1] == "decode" || args[1] == "cancel" || args[1] == "collision") {
            require(args.size() == 4, "invalid decode arguments");
            std::atomic_bool cancelled = false;
            bool collided = false;
            const auto samples = decodeCompressedAudio(args[2], args[3], cancelled, [&](qint64 count) {
                if (count > 4096 && args[1] == "cancel") cancelled = true;
                if (count > 4096 && args[1] == "collision" && !collided) {
                    writeNew(args[3], "older output created during preparation");
                    collided = true;
                }
            });
            std::cout << "PASS normalized samples=" << samples << '\n';
        } else {
            require(args[1] == "render" && args.size() == 6, "invalid render arguments");
            {
                std::unique_ptr<Mlt::Repository> repository(Mlt::Factory::init(std::getenv("MLT_REPOSITORY")));
                require(repository != nullptr, "MLT factory unavailable");
                render(args[2], args[3], args[4].toInt(), args[5]);
            }
            Mlt::Factory::close();
        }
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        Mlt::Factory::close();
        return 1;
    }
}
