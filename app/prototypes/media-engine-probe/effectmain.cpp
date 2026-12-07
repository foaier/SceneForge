#include "effectgraph.h"
#include "probechecks.h"
#ifdef SCENEFORGE_PROBE_OPENCV
#include "motionanalysis.h"
#endif

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <array>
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
    QStringList supported{"mask-enabled", "mask-corrected", "mask-disabled", "mask-baseline",
        "motion-linear", "motion-step", "motion-rotate", "motion-disabled",
        "stabilize-enabled", "stabilize-disabled", "stabilize-baseline"};
#ifdef SCENEFORGE_PROBE_OPENCV
    supported.append({"tracking-enabled", "tracking-corrected", "tracking-disabled", "tracking-lost-enabled",
        "stabilize-analysis-enabled", "stabilize-analysis-corrected", "stabilize-analysis-disabled"});
    if (scenario == "tracking-analyze" || scenario == "tracking-lost-analyze" || scenario == "stabilize-analyze") {
        auto settings = profile();
        settings.set_width(320);
        settings.set_height(180);
        analyzeMotion(settings, directory, scenario.chopped(8), destination);
        return;
    }
#endif
    require(supported.contains(scenario) && (order == "sequential" || order == "shuffled"),
            "unsupported effect scenario/order");
    auto settings = profile();
    settings.set_width(320);
    settings.set_height(180);
    auto graph = effectGraph(settings, directory, scenario);
    std::vector<int> positions(31);
    std::iota(positions.begin(), positions.end(), 0);
    if (order == "shuffled") {
        const auto repeated = positions;
        positions.insert(positions.end(), repeated.begin(), repeated.end());
        std::mt19937 random(506005);
        std::shuffle(positions.begin(), positions.end(), random);
    }
    QFile output(destination);
    require(output.open(QIODevice::WriteOnly | QIODevice::NewOnly), "refuse existing/unwritable output");
    QJsonArray frames;
    for (const int position : positions) {
        auto frame = frameAt(*graph, position);
        int width = 320;
        int height = 180;
        auto format = mlt_image_rgba;
        const uint8_t *pixels = frame->get_image(format, width, height);
        require(pixels && format == mlt_image_rgba && width == 320 && height == 180,
                "effect output pixels unavailable");
        require(output.write(reinterpret_cast<const char *>(pixels), 320 * 180 * 4) == 320 * 180 * 4,
                "effect output write failed");
        frames.append(position);
    }
    require(output.flush(), "effect output flush failed");
    output.close();
    QFile receipt(destination + ".json");
    require(receipt.open(QIODevice::WriteOnly | QIODevice::NewOnly), "refuse existing receipt");
    const QByteArray bytes = QJsonDocument(QJsonObject{{"scenario", scenario}, {"order", order},
        {"width", 320}, {"height", 180}, {"format", "rgba"}, {"positions", frames}}).toJson();
    require(receipt.write(bytes) == bytes.size() && receipt.flush(), "receipt write failed");
}

} // 匿名命名空间

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    const QStringList args = application.arguments();
    if (args.size() != 5)
        return 2;
    int result = 0;
    try {
        std::unique_ptr<Mlt::Repository> repository(Mlt::Factory::init(std::getenv("MLT_REPOSITORY")));
        sceneforge::probe::require(repository != nullptr, "MLT repository unavailable");
        render(args[1], args[2], args[3], args[4]);
    } catch (const std::exception &error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        result = 1;
    }
    Mlt::Factory::close();
    return result;
}
