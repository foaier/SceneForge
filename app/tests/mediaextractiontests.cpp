#include "../src/media/decodedmediaprobeclient.h"
#include "../src/media/mediaextractworker.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QProcess>
#include <QTemporaryDir>
#include <iostream>
#include <stdexcept>

using namespace sceneforge::media;
namespace {
void require(bool ok, const QString& message) { if (!ok) throw std::runtime_error(message.toStdString()); }
void run(const QString& program, const QStringList& args)
{
    QProcess process; process.start(program, args);
    require(process.waitForFinished(60000) && process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0,
        QString::fromUtf8(process.readAllStandardError()));
}
DecodedProbeRequest request(const QString& path, int stream)
{
    QFile file(path); require(file.open(QIODevice::ReadOnly), file.errorString());
    const auto bytes = file.readAll();
    return {path, QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex()), bytes.size(), stream, 120000};
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    try {
        require(app.arguments().size() == 3, QStringLiteral("ffmpeg/worker paths required"));
        const QString ffmpeg = app.arguments()[1], worker = app.arguments()[2]; QTemporaryDir root;
        require(root.isValid(), QStringLiteral("temporary directory"));
        const auto video = root.filePath("source.mkv"), audio = root.filePath("source.wav");
        run(ffmpeg, {"-nostdin", "-v", "error", "-y", "-f", "lavfi", "-i", "testsrc2=size=80x48:rate=25:duration=1",
            "-c:v", "ffv1", "-threads", "2", video});
        run(ffmpeg, {"-nostdin", "-v", "error", "-y", "-f", "lavfi", "-i", "sine=frequency=997:sample_rate=48000:duration=1",
            "-ac", "2", "-c:a", "pcm_s16le", audio});
        std::atomic_bool cancelled{false}; QString error; DecodedStreamProbe videoProbe, audioProbe;
        require(probeMediaInWorker(worker, request(video, 0), cancelled, &videoProbe, &error), error);
        require(probeMediaInWorker(worker, request(audio, 0), cancelled, &audioProbe, &error), error);
        MediaExtractionArtifact frame;
        require(frame.prepareFrame(worker, request(video, 0), videoProbe, 5, cancelled, &error), error);
        const auto frameOutput = root.filePath("frame.png");
        require(publishMediaExtraction(frame, frameOutput, 512LL * 1024 * 1024, QJsonObject{{"sourceAssetId", "video"}}, cancelled, &error), error);
        require(QFileInfo(frameOutput).size() == frame.fileSize() && frame.kind() == "frame-png", "frame receipt/output mismatch");
        require(QFileInfo::exists(root.filePath("frame.sceneforge.json")), "frame provenance missing");
        MediaExtractionArtifact extractedAudio;
        require(extractedAudio.prepareAudio(worker, request(audio, 0), audioProbe, cancelled, &error), error);
        const auto audioOutput = root.filePath("audio.wav");
        require(publishMediaExtraction(extractedAudio, audioOutput, 1024LL * 1024 * 1024, QJsonObject{{"sourceAssetId", "audio"}}, cancelled, &error), error);
        require(QFileInfo(audioOutput).size() == extractedAudio.fileSize() && extractedAudio.kind() == "audio-float-wav", "audio receipt/output mismatch");
        require(QFileInfo::exists(root.filePath("audio.sceneforge.json")), "audio provenance missing");
        // Existing targets are never replaced, and one failed item does not affect a completed item.
        require(!publishMediaExtraction(extractedAudio, frameOutput, 1024LL * 1024 * 1024, QJsonObject{{"sourceAssetId", "audio"}}, cancelled, &error)
            && QFileInfo(frameOutput).size() > 0, "existing target was overwritten");
        std::atomic_bool stopped{true}; MediaExtractionArtifact cancelledTask;
        require(!cancelledTask.prepareFrame(worker, request(video, 0), videoProbe, 1, stopped, &error)
            && cancelledTask.path().isEmpty(), "cancelled task produced an artifact");
        std::cout << "PASS independent frame/audio extraction, source identity, bounded receipts, cancellation, failure isolation and no-overwrite publishing\n";
        return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
