#include "../../src/platform/nativespeech.h"
#include "../../src/media/waveaudio.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <iostream>
#include <stdexcept>

using namespace sceneforge;
namespace {
void require(bool ok, const QString& message) { if (!ok) throw std::runtime_error(message.toStdString()); }
void verify()
{
    QTemporaryDir root; std::atomic_bool stop(false);
    const auto available = platform::installedNativeSpeechVoices(stop);
    require(available.error.isEmpty() && !available.voices.isEmpty(), available.error + " No installed system voices");
    for (const auto& voice : available.voices) {
        std::cout << "VOICE " << voice.name.toStdString() << " language=" << voice.language.toStdString() << '\n';
        const auto path = root.filePath(voice.language + ".wav");
        const auto text = voice.language.startsWith("zh") ? QStringLiteral("天亮后，我们在车站见。") : QStringLiteral("We will meet at the station after sunrise.");
        auto result = platform::synthesizeNativeSpeech(voice, text, 0, path, stop);
        require(result.success && result.bytes > 44, result.error);
        media::WaveAudioInfo format; QString error; QByteArray pcm;
        require(media::probeWaveAudio(path, &format, &error) && format.durationMilliseconds() > 200
            && media::readWaveAudioFrames(path, format, 0, format.frameCount, &pcm, &error), error);
        require(pcm != QByteArray(pcm.size(), '\0'), "Synthesis returned silence");
        // 不播放生成声音；这里只验证实际引擎输出，听感单独验收。
        require(!platform::synthesizeNativeSpeech(voice, text, 0, path, stop).success, "Existing original overwritten");
        const auto faster = root.filePath(voice.language + "-fast.wav");
        result = platform::synthesizeNativeSpeech(voice, text, 5, faster, stop); require(result.success, result.error);
        media::WaveAudioInfo fast; require(media::probeWaveAudio(faster, &fast, &error) && fast.frameCount < format.frameCount, "Rate ignored");
        auto changed = voice; changed.engineId += "unknown";
        require(!platform::synthesizeNativeSpeech(changed, text, 0, root.filePath("bad.wav"), stop).success, "Changed voice accepted");
    }
    const auto voice = available.voices.first(); const auto cancelledPath = root.filePath("cancelled.wav");
    auto result = platform::synthesizeNativeSpeech(voice, QStringLiteral("这是一个较长的本机语音生成取消测试。").repeated(100), -10, cancelledPath, stop, [&] { stop.store(true); });
    require(result.cancelled && !result.success && !QFileInfo::exists(cancelledPath), "In-flight cancellation leaked output: " + result.error);
    stop.store(false);
    result = platform::synthesizeNativeSpeech(voice, "<audio src=\"https://example.invalid/voice.wav\"/> & literal text", 0, cancelledPath, stop);
    require(result.success, "Literal XML treated as markup: " + result.error); QFile::remove(cancelledPath);
    require(!platform::synthesizeNativeSpeech(voice, QString(2001, 'x'), 0, cancelledPath, stop).success
        && !platform::synthesizeNativeSpeech(voice, "test", 11, cancelledPath, stop).success, "Invalid request accepted");
    result = platform::synthesizeNativeSpeech(voice, "Callback failure", 0, cancelledPath, stop,
        [] { throw std::runtime_error("progress failure"); });
    require(!result.success && !result.error.isEmpty() && !QFileInfo::exists(cancelledPath), "Callback error published output");
    result = platform::synthesizeNativeSpeech(voice, "Target appeared during synthesis", 0, cancelledPath, stop, [&] {
        if (!QFileInfo::exists(cancelledPath)) { QFile f(cancelledPath); require(f.open(QIODevice::WriteOnly), "race fixture"); f.write("existing file"); }
    });
    QFile existing(cancelledPath); require(existing.open(QIODevice::ReadOnly), "race file missing");
    require(!result.success && existing.readAll() == "existing file", "Concurrent target overwritten");
    existing.close(); QFile::remove(cancelledPath);
    stop.store(true); require(!platform::synthesizeNativeSpeech(voice, "cancel", 0, cancelledPath, stop).success
        && !QFileInfo::exists(cancelledPath), "Pre-cancel ignored");
    std::cout << "PASS real installed voices, non-silent WAV, rate, literal text, stale identity, no overwrite, cancellation and limits\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    try { verify(); return 0; } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
