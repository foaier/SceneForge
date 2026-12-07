#include "processmetrics.h"
#include "probechecks.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>

#include <algorithm>
#include <cstdlib>
#include <iostream>

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    const auto args = application.arguments();
    if (args.size() != 2) return 2;
    using namespace sceneforge::probe;
    try {
        QJsonArray iterations;
        QJsonObject loaded;
        QElapsedTimer timer;
        timer.start();
        {
            std::unique_ptr<Mlt::Repository> repository(Mlt::Factory::init(std::getenv("MLT_REPOSITORY")));
            require(repository != nullptr, "runtime factory unavailable");
            for (int iteration = 0; iteration < 16; ++iteration) {
                checkFiles(iteration % 2 != 0);
                checkFileComposite(iteration % 2 != 0, true);
                checkFileAudio();
                auto sample = processMetrics(false);
                sample.insert("iteration", iteration);
                iterations.append(sample);
                if (iteration == 15) loaded = processMetrics(true);
            }
        }
        Mlt::Factory::close();
        const auto afterClose = processMetrics(false);
        // 前四轮用于库/解码器缓存预热；记录实际数值，同时用明确上限发现失控。
        const auto baseline = iterations[3].toObject();
        qint64 maximumPrivate = 0;
        qint64 maximumHandles = 0;
        for (qsizetype index = 4; index < iterations.size(); ++index) {
            const auto sample = iterations[index].toObject();
            maximumPrivate = std::max(maximumPrivate, sample["privateBytes"].toInteger());
            maximumHandles = std::max(maximumHandles, sample["handles"].toInteger());
        }
        const auto growth = maximumPrivate - baseline["privateBytes"].toInteger();
        const auto handleGrowth = maximumHandles - baseline["handles"].toInteger();
        const bool bounded = maximumPrivate <= 512LL * 1024 * 1024 && growth <= 32LL * 1024 * 1024 && handleGrowth <= 8;
        const QJsonObject receipt{{"status", bounded ? "passed" : "failed"}, {"iterations", iterations},
            {"elapsedMs", timer.elapsed()}, {"loaded", loaded}, {"afterFactoryClose", afterClose},
            {"privateGrowthAfterWarmup", growth}, {"handleGrowthAfterWarmup", handleGrowth},
            {"limits", QJsonObject{{"maximumPrivateBytes", 512LL * 1024 * 1024},
                {"growthBytes", 32LL * 1024 * 1024}, {"handleGrowth", 8}}}};
        QFile output(args[1]);
        const auto data = QJsonDocument(receipt).toJson();
        require(output.open(QIODevice::WriteOnly | QIODevice::NewOnly)
                    && output.write(data) == data.size() && output.flush(), "runtime receipt unavailable");
        require(bounded, "runtime graph resources outside probe bounds");
        std::cout << "PASS runtime lifecycle\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        Mlt::Factory::close();
        return 1;
    }
}
