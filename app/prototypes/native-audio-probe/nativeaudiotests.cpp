#include "../../src/platform/nativeaudiodecoder.h"
#include "../../tests/wavefixture.h"
#include "../../tests/mp3fixture.h"
#include "encodedfixture.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFileInfo>
#include <QTemporaryDir>
#include <algorithm>
#include <iostream>
#include <stdexcept>
#ifdef Q_OS_WIN
#include <windows.h>
#include <mfapi.h>
#endif

using namespace sceneforge;
namespace {
void require(bool ok, const QString& message) { if (!ok) throw std::runtime_error(message.toStdString()); }
QByteArray digest(const QString& path)
{ QFile f(path); require(f.open(QIODevice::ReadOnly), "hash input"); return QCryptographicHash::hash(f.readAll(), QCryptographicHash::Sha256); }
void verify(const QString& source, const QString& destination, bool exact)
{
    const auto before = digest(source); std::atomic_bool cancelled(false); int calls = 0;
    auto decoded = platform::decodeNativeAudio(source, destination, cancelled, [&](qint64) { ++calls; });
    require(decoded.success, "decode " + QFileInfo(source).suffix() + ": " + decoded.error);
    media::WaveAudioInfo actual; QString error;
    require(media::probeWaveAudio(destination, &actual, &error) && actual == decoded.format && calls > 0, "invalid decoded wave: " + error);
    require(actual.durationMilliseconds() >= 750 && actual.durationMilliseconds() <= 1200 && actual.bitsPerSample == 16, "unexpected decoded duration");
    QByteArray pcm;
    require(media::readWaveAudioFrames(destination, actual, 0, actual.frameCount, &pcm, &error), error);
    require(std::all_of(pcm.begin(), pcm.end(), [](char b) { return b == 0; }), "silence unexpectedly changed");
    require(digest(source) == before, "source modified");
    if (exact) require(digest(destination) == before, "PCM roundtrip not exact");
    const auto outputBefore = digest(destination);
    require(!platform::decodeNativeAudio(source, destination, cancelled).success && digest(destination) == outputBefore, "existing output overwritten");
    std::cout << "PASS " << QFileInfo(source).suffix().toStdString() << " -> PCM, " << actual.durationMilliseconds() << "ms\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    try {
        QTemporaryDir root; require(root.isValid(), "temporary directory");
        const auto wav = root.filePath(QStringLiteral("中文 源音频.wav")); require(writeSilentWave(wav), "wave fixture");
        verify(wav, root.filePath("decoded.wav"), true);
        std::atomic_bool cancelled(false);
        const auto aborted = root.filePath("cancelled.wav");
        auto result = platform::decodeNativeAudio(wav, aborted, cancelled, [&](qint64) { cancelled.store(true); });
        require(!result.success && result.cancelled && !QFileInfo::exists(aborted), "cancel leaked output");
        cancelled.store(false);
        const auto invalid = root.filePath("bad.mp3"); QFile f(invalid); require(f.open(QIODevice::WriteOnly) && f.write("not an audio file") > 0, "invalid fixture"); f.close();
        result = platform::decodeNativeAudio(invalid, root.filePath("bad-output.wav"), cancelled);
        require(!result.success && !result.error.isEmpty() && !QFileInfo::exists(root.filePath("bad-output.wav")), "invalid input accepted");
#ifdef Q_OS_WIN
        require(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) && SUCCEEDED(MFStartup(MF_VERSION)), "encoder runtime");
        for (const auto& extension : {QString("m4a"), QString("aac")}) {
            QString error; const auto encoded = root.filePath("silent." + extension);
            require(writeEncodedSilence(encoded, false, &error), "encoder " + extension + ": " + error);
            verify(encoded, root.filePath("decoded-" + extension + ".wav"), false);
        }
        const auto mp3 = root.filePath("synthetic-silence.mp3"); require(writeSilentMp3(mp3), "mp3 fixture");
        verify(mp3, root.filePath("decoded-mp3.wav"), false);
        MFShutdown(); CoUninitialize();
#endif
        std::cout << "PASS cancellation, output preservation, corrupt input and source integrity\n";
        return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
