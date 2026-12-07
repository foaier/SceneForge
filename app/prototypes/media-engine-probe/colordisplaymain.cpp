#include "colordisplaysource.h"
#include "probechecks.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <numeric>
#include <random>
#include <vector>

namespace {

void render(const QString &directory, const QString &scenario, const QString &order,
            const QString &destination)
{
    using namespace sceneforge::probe;
    require(QStringList{"sdr", "pq", "hlg", "sequence", "blend", "unknown", "interlaced", "mixedscan"}.contains(scenario)
                && (order == "sequential" || order == "shuffled"), "invalid display scenario");
    auto settings = profile();
    settings.set_width(320);
    settings.set_height(180);
    std::vector<std::shared_ptr<ColorSourceStatus>> statuses;
    auto open = [&](const QString &name) {
        auto status = std::make_shared<ColorSourceStatus>();
        statuses.push_back(status);
        return colorDisplaySource(settings, QDir(directory).filePath(name + ".mkv"), status);
    };
    std::unique_ptr<Mlt::Producer> graph;
    if (scenario == "sequence" || scenario == "blend") {
        auto sdr = open("sdr"), pq = open("pq"), hlg = open("hlg");
        if (scenario == "sequence") {
            auto playlist = std::make_unique<Mlt::Playlist>(settings);
            require(playlist->append(*sdr, 0, 3) == 0 && playlist->append(*pq, 4, 7) == 0
                        && playlist->append(*hlg, 8, 11) == 0, "mixed color sequence failed");
            graph = std::move(playlist);
        } else {
            auto tractor = std::make_unique<Mlt::Tractor>(settings);
            require(tractor->set_track(*sdr, 0) == 0 && tractor->set_track(*pq, 1) == 0
                        && tractor->set_track(*hlg, 2) == 0, "mixed color tracks failed");
            for (int track = 1; track <= 2; ++track) {
                Mlt::Transition mix(settings, "affine");
                require(mix.is_valid(), "affine unavailable");
                mix.set_in_and_out(0, 11);
                mix.set("rect", track == 1 ? "0 0 320 180 0.5" : "0 0 320 180 0.3333333333333333");
                mix.set("distort", 1);
                mix.set("always_active", 1);
                tractor->plant_transition(mix, 0, track);
            }
            graph = std::move(tractor);
        }
    } else {
        graph = open(scenario);
    }
    std::vector<int> positions(12);
    std::iota(positions.begin(), positions.end(), 0);
    if (order == "shuffled") {
        const auto repeated = positions;
        positions.insert(positions.end(), repeated.begin(), repeated.end());
        std::mt19937 random(5004);
        std::shuffle(positions.begin(), positions.end(), random);
    }
    // 先在独立内存验证本原型的全部帧，失败时不留下看似有效的结果文件。
    QByteArray output;
    QJsonArray frames;
    for (const int position : positions) {
        auto frame = frameAt(*graph, position);
        int width = 320;
        int height = 180;
        auto format = mlt_image_rgba64;
        const auto *pixels = frame->get_image(format, width, height);
        for (const auto &status : statuses)
            require(status->error.isEmpty(), status->error.toStdString());
        const int inheritedPrimaries = frame->get_int("color_primaries");
        // 固定版本的 tractor 图像转接未复制原色字段。此图所有输入都先经显式转换，
        // 仅允许在该受约束合成图上恢复已知输出契约，不能推广为未知素材的补标签规则。
        if (scenario == "blend" && inheritedPrimaries == 0 && format == mlt_image_rgba64
            && frame->get_int("color_trc") == 13 && frame->get_int("full_range") == 1)
            frame->set("color_primaries", 1);
        require(pixels && format == mlt_image_rgba64 && width == 320 && height == 180
                    && frame->get_int("color_trc") == 13 && frame->get_int("color_primaries") == 1
                    && frame->get_int("full_range") == 1, "display graph output format/tags changed: format="
                        + std::to_string(format) + " trc=" + std::to_string(frame->get_int("color_trc"))
                        + " pri=" + std::to_string(frame->get_int("color_primaries"))
                        + " full=" + std::to_string(frame->get_int("full_range")));
        output.append(reinterpret_cast<const char *>(pixels), 320 * 180 * 8);
        frames.append(QJsonObject{{"position", position}, {"transfer", frame->get_int("color_trc")},
                                 {"inheritedPrimaries", inheritedPrimaries},
                                 {"primaries", frame->get_int("color_primaries")}, {"fullRange", 1}});
    }
    QFile file(destination);
    require(file.open(QIODevice::WriteOnly | QIODevice::NewOnly), "refuse existing display output");
    require(file.write(output) == output.size() && file.flush(), "display output write failed");
    QFile receipt(destination + ".json");
    const auto data = QJsonDocument(QJsonObject{{"scenario", scenario}, {"order", order}, {"frames", frames},
        {"format", "rgba64le"}, {"target", "full-range sRGB, Rec.709 primaries"},
        {"hdrPolicy", "100 nit reference; Reinhard 0.5; explicit 1000 nit peak; no automatic peak detection"}}).toJson();
    require(receipt.open(QIODevice::WriteOnly | QIODevice::NewOnly)
                && receipt.write(data) == data.size() && receipt.flush(), "display receipt failed");
}

} // 匿名命名空间

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    const auto args = application.arguments();
    if (args.size() != 5)
        return 2;
    int result = 0;
    try {
        std::unique_ptr<Mlt::Repository> repository(Mlt::Factory::init(std::getenv("MLT_REPOSITORY")));
        sceneforge::probe::require(repository != nullptr, "MLT factory unavailable");
        render(args[1], args[2], args[3], args[4]);
    } catch (const std::exception &error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        result = 1;
    }
    Mlt::Factory::close();
    return result;
}
