#include "pcmsignalanalysis.h"
#include "waveaudio.h"
#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <atomic>
#include <iostream>
#include <stdexcept>

using namespace sceneforge::media;

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    if (app.arguments().size() != 2) {
        std::cerr << "usage: AudioNaturalMediaReview input.wav\n";
        return 2;
    }
    const auto arguments = app.arguments();
    WaveAudioInfo format;
    QString error;
    const auto& path = arguments[1];
    if (!probeWaveAudio(path, &format, &error)) {
        std::cerr << error.toStdString() << '\n';
        return 1;
    }
    std::atomic_bool cancelled(false);
    const auto result = analyzePcmSignal(path, format, 0, format.frameCount, cancelled);
    if (!result.success) {
        std::cerr << result.error.toStdString() << '\n';
        return 1;
    }
    auto report = QJsonObject::fromVariantMap(result.report);
    report.insert("sourceFrameCount", format.frameCount);
    report.insert("sourceSampleRate", format.sampleRate);
    report.insert("sourceChannels", format.channels);
    report.insert("sourceFloatingPoint", format.floatingPoint);
    const auto json = QJsonDocument(report).toJson(QJsonDocument::Indented);
    std::cout << json.constData();
    return 0;
}
