#include "../src/media/mediaprocessingcontroller.h"
#include <QCoreApplication>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>
#include <iostream>

using sceneforge::media::MediaProcessingController;

namespace {
void require(bool condition, const QString& message)
{
    if (!condition) { std::cerr << "FAIL: " << message.toStdString() << '\n'; std::exit(1); }
}

void run(const QString& ffmpeg, const QStringList& arguments)
{
    QProcess process;
    process.start(ffmpeg, arguments);
    require(process.waitForStarted(5000) && process.waitForFinished(120000)
        && process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0,
        QString::fromLocal8Bit(process.readAllStandardError()));
}

QJsonArray probeStreams(const QString& ffmpeg, const QString& path)
{
    const QString ffprobe = QFileInfo(ffmpeg).dir().filePath("ffprobe.exe");
    QProcess process; process.start(ffprobe, {"-v", "error", "-show_entries", "stream=codec_type,width,height,r_frame_rate,channels,sample_rate", "-of", "json", path});
    require(process.waitForStarted(5000) && process.waitForFinished(15000) && process.exitCode() == 0,
        QString::fromLocal8Bit(process.readAllStandardError()));
    const auto document = QJsonDocument::fromJson(process.readAllStandardOutput());
    require(document.isObject(), "output stream properties decode as JSON");
    const auto streams = document.object().value("streams").toArray();
    require(!streams.isEmpty(), "output stream properties exist");
    return streams;
}

void waitFor(MediaProcessingController& controller)
{
    for (int i = 0; i < 600 && controller.busy(); ++i) { QCoreApplication::processEvents(); QThread::msleep(50); }
    require(!controller.busy(), QStringLiteral("media processing did not finish"));
}

QVariantList sourceList(const QStringList& paths)
{
    QVariantList result;
    for (const auto& path : paths) result.append(QVariantMap{{"path", path}, {"rightsStatus", "test-authorized"}});
    return result;
}

void convertAndBatch(const QString& ffmpeg, const QString& root)
{
    const QString video = QDir(root).filePath("red.mp4"), second = QDir(root).filePath("blue.mp4"), bad = QDir(root).filePath("audio-only.mp4");
    run(ffmpeg, {"-nostdin", "-v", "error", "-y", "-f", "lavfi", "-i", "color=c=red:s=96x64:r=25:d=0.4", "-f", "lavfi", "-i", "sine=frequency=800:sample_rate=48000:d=0.4", "-shortest", "-c:v", "libopenh264", "-c:a", "aac", video});
    run(ffmpeg, {"-nostdin", "-v", "error", "-y", "-f", "lavfi", "-i", "color=c=blue:s=96x64:r=25:d=0.4", "-f", "lavfi", "-i", "sine=frequency=500:sample_rate=48000:d=0.4", "-shortest", "-c:v", "libopenh264", "-c:a", "aac", second});
    run(ffmpeg, {"-nostdin", "-v", "error", "-y", "-f", "lavfi", "-i", "sine=frequency=900:sample_rate=48000:d=0.4", "-c:a", "aac", bad});
    const auto before = QFileInfo(video).size();
    MediaProcessingController controller(nullptr, ffmpeg);
    const auto prepared = controller.prepare(sourceList({video, bad}), QVariantMap{{"operation", "convert"}, {"outputDirectory", root}, {"format", "mp4"},
        {"maximumDimension", 64}, {"orientation", 90}, {"frameRate", "30"}, {"channels", 2}});
    require(prepared.value("ok").toBool() && prepared.value("requiresConfirmation").toBool(), "conversion plan");
    controller.setAcknowledged(true); require(controller.start(), controller.message()); waitFor(controller);
    require(controller.status() == "partial", controller.message() + QString::fromUtf8(QJsonDocument::fromVariant(controller.rows()).toJson()));
    const auto rows = controller.rows(); require(rows.size() == 2, "batch rows retained");
    require(rows.at(0).toMap().value("state") == "completed" && rows.at(1).toMap().value("state") == "failed", "success and failure isolated");
    const QString output = rows.at(0).toMap().value("output").toString();
    require(QFileInfo(output).isFile() && QFileInfo(output + ".sceneforge.json").isFile(), "converted output and provenance");
    require(QFileInfo(video).size() == before, "source was not overwritten");
    QFile provenanceFile(output + ".sceneforge.json"); require(provenanceFile.open(QIODevice::ReadOnly), "conversion provenance opens");
    const auto provenance = QJsonDocument::fromJson(provenanceFile.readAll()).object();
    require(provenance.value("sources").toArray().size() == 1
        && provenance.value("sources").toArray().first().toObject().value("rightsStatus").toString() == "test-authorized",
        "conversion provenance records source identity and rights status");
    const auto convertedStreams = probeStreams(ffmpeg, output);
    const auto convertedProperties = convertedStreams.first().toObject();
    require(convertedProperties.value("width").toInt() == 42 && convertedProperties.value("height").toInt() == 64
        && convertedProperties.value("r_frame_rate").toString() == "30/1", "conversion applies explicit size, orientation and frame rate");
    require(convertedStreams.size() > 1 && convertedStreams.at(1).toObject().value("channels").toInt() == 2,
        "conversion applies explicit output channel count");
    QFile::remove(bad);
    require(QFile::copy(video, bad), "repair failed input for retry");
    const auto firstDigest = rows.at(0).toMap().value("outputSha256").toString();
    require(controller.retryIncomplete() && !controller.acknowledged(), "failed rows can be reviewed and retried");
    require(controller.rows().at(0).toMap().value("outputSha256").toString() == firstDigest,
        "completed rows stay visible before retry starts");
    controller.setAcknowledged(true); require(controller.start(), controller.message()); waitFor(controller);
    const auto retried = controller.rows();
    require(controller.status() == "completed" && retried.size() == 2
        && retried.at(0).toMap().value("state") == "completed" && retried.at(1).toMap().value("state") == "completed"
        && retried.at(0).toMap().value("outputSha256").toString() == firstDigest,
        controller.message() + QString::fromUtf8(QJsonDocument::fromVariant(retried).toJson()));
}

void formatsAndCropValidation(const QString& ffmpeg, const QString& root)
{
    const QString video = QDir(root).filePath("red.mp4");
    for (const QString format : {"mov", "mkv", "webm", "wav"}) {
        MediaProcessingController controller(nullptr, ffmpeg);
        QVariantMap options{{"operation", "convert"}, {"outputDirectory", root}, {"format", format},
            {"maximumDimension", 0}, {"orientation", 0}, {"videoBitrate", 0}};
        const auto prepared = controller.prepare(sourceList({video}), options);
        require(prepared.value("ok").toBool(), QStringLiteral("%1 conversion plan: %2").arg(format, prepared.value("error").toString()));
        controller.setAcknowledged(true); require(controller.start(), controller.message()); waitFor(controller);
        require(controller.rows().size() == 1 && controller.rows().first().toMap().value("state") == "completed",
            QStringLiteral("%1 conversion: %2 %3").arg(format, controller.message(),
                QString::fromUtf8(QJsonDocument::fromVariant(controller.rows()).toJson())));
        const QString output = controller.rows().first().toMap().value("output").toString();
        require(QFileInfo(output).isFile() && QFileInfo(output + ".sceneforge.json").isFile(), QStringLiteral("%1 output published").arg(format));
    }
    const QString cropOutputDirectory = QDir(root).filePath("crop-validation");
    require(QDir().mkpath(cropOutputDirectory), "crop validation output directory");
    MediaProcessingController outOfBounds(nullptr, ffmpeg);
    const auto rejected = outOfBounds.prepare(sourceList({video}), QVariantMap{{"operation", "convert"}, {"outputDirectory", cropOutputDirectory},
        {"format", "mp4"}, {"cropX", 90}, {"cropY", 0}, {"cropWidth", 20}, {"cropHeight", 16}});
    require(!rejected.value("ok").toBool() && rejected.value("error").toString().contains("超出"),
        QStringLiteral("crop rectangle outside source rejected: %1").arg(rejected.value("error").toString()));
    MediaProcessingController partialCrop(nullptr, ffmpeg);
    require(!partialCrop.prepare(sourceList({video}), QVariantMap{{"operation", "convert"}, {"outputDirectory", cropOutputDirectory},
        {"format", "mp4"}, {"cropWidth", 20}, {"cropHeight", 0}}).value("ok").toBool(), "partial crop dimensions rejected");
}

void cancelIndividualAndPreserveSource(const QString& ffmpeg, const QString& root)
{
    const QString source = QDir(root).filePath("cancel-source.mp4");
    run(ffmpeg, {"-nostdin", "-v", "error", "-y", "-f", "lavfi", "-i", "testsrc2=size=1280x720:rate=30:duration=12",
        "-an", "-c:v", "libopenh264", "-pix_fmt", "yuv420p", source});
    const auto before = QFileInfo(source).size();
    MediaProcessingController controller(nullptr, ffmpeg);
    require(controller.prepare(sourceList({source}), QVariantMap{{"operation", "convert"}, {"outputDirectory", root},
        {"format", "mp4"}, {"maximumDimension", 640}, {"frameRate", "source"}, {"channels", 0}}).value("ok").toBool(), "individual cancellation plan");
    controller.setAcknowledged(true); require(controller.start(), controller.message()); controller.cancelItem(0); waitFor(controller);
    const auto rows = controller.rows();
    require(controller.status() == "cancelled" && rows.size() == 1
        && rows.first().toMap().value("state").toString() == QStringLiteral("cancelled")
        && !QFileInfo::exists(QDir(root).filePath("cancel-source-converted.mp4")),
        QStringLiteral("individual cancellation is visible and publishes no partial output: %1 %2")
            .arg(controller.message(), QString::fromUtf8(QJsonDocument::fromVariant(rows).toJson())));
    require(QFileInfo(source).size() == before, "individual cancellation preserves source");
}

void concatMixReplace(const QString& ffmpeg, const QString& root)
{
    const QString red = QDir(root).filePath("red.mp4"), blue = QDir(root).filePath("blue.mp4");
    const QString redVideo = QDir(root).filePath("red-video-only.mp4"), blueVideo = QDir(root).filePath("blue-video-only.mp4");
    run(ffmpeg, {"-nostdin", "-v", "error", "-y", "-f", "lavfi", "-i", "color=c=red:s=96x64:r=25:d=0.4", "-c:v", "libopenh264", redVideo});
    run(ffmpeg, {"-nostdin", "-v", "error", "-y", "-f", "lavfi", "-i", "color=c=blue:s=96x64:r=25:d=0.4", "-c:v", "libopenh264", blueVideo});
    MediaProcessingController concat(nullptr, ffmpeg);
    const QString joined = QDir(root).filePath("joined.mp4");
    require(concat.prepare(sourceList({redVideo, blueVideo}), QVariantMap{{"operation", "concat"}, {"outputDirectory", root}, {"destination", joined}}).value("ok").toBool(), "concat plan");
    concat.setAcknowledged(true); require(concat.start(), concat.message()); waitFor(concat);
    require(concat.status() == "completed", concat.message() + QString::fromUtf8(QJsonDocument::fromVariant(concat.rows()).toJson()));
    require(QFileInfo(joined).isFile(), "concat output");
    QFile concatManifest(joined + ".sceneforge.json"); require(concatManifest.open(QIODevice::ReadOnly), "concat provenance opens");
    const auto concatSources = QJsonDocument::fromJson(concatManifest.readAll()).object().value("sources").toArray();
    require(concatSources.size() == 2 && concatSources.at(0).toObject().value("sha256").toString().size() == 64
        && concatSources.at(1).toObject().value("sha256").toString().size() == 64,
        "concat provenance includes every source digest");
    const QString brokenPath = QDir(root).filePath("broken-concat-input.bin");
    QFile broken(brokenPath); require(broken.open(QIODevice::WriteOnly) && broken.write("not media") == 9, "broken concat fixture"); broken.close();
    MediaProcessingController failedConcat(nullptr, ffmpeg);
    const QString failedOutput = QDir(root).filePath("failed-concat.mp4");
    require(failedConcat.prepare(sourceList({redVideo, brokenPath}),
        QVariantMap{{"operation", "concat"}, {"outputDirectory", root}, {"destination", failedOutput}, {"format", "mp4"}}).value("ok").toBool(), "failed concat plan");
    failedConcat.setAcknowledged(true); require(failedConcat.start(), failedConcat.message()); waitFor(failedConcat);
    const auto failedConcatRows = failedConcat.rows();
    require(failedConcatRows.size() == 1 && failedConcatRows.first().toMap().value("state") == "failed"
        && !QFileInfo::exists(failedOutput), QStringLiteral("failed concat isolation (rows=%1 state=%2 outputExists=%3 message=%4)")
            .arg(failedConcatRows.size())
            .arg(failedConcatRows.isEmpty() ? QStringLiteral("missing") : failedConcatRows.first().toMap().value("state").toString())
            .arg(QFileInfo::exists(failedOutput))
            .arg(failedConcatRows.isEmpty() ? QStringLiteral("missing") : failedConcatRows.first().toMap().value("message").toString()));
    const QString audio1 = QDir(root).filePath("one.wav"), audio2 = QDir(root).filePath("two.wav");
    run(ffmpeg, {"-nostdin", "-v", "error", "-y", "-f", "lavfi", "-i", "sine=frequency=400:sample_rate=48000:d=0.3", "-c:a", "pcm_s16le", audio1});
    run(ffmpeg, {"-nostdin", "-v", "error", "-y", "-f", "lavfi", "-i", "sine=frequency=700:sample_rate=48000:d=0.3", "-c:a", "pcm_s16le", audio2});
    MediaProcessingController mix(nullptr, ffmpeg); const QString mixed = QDir(root).filePath("mixed.wav");
    require(mix.prepare(sourceList({audio1, audio2}), QVariantMap{{"operation", "mixAudio"}, {"outputDirectory", root}, {"destination", mixed}, {"format", "wav"}}).value("ok").toBool(), "mix plan");
    mix.setAcknowledged(true); require(mix.start(), mix.message()); waitFor(mix);
    require(mix.status() == "completed" && QFileInfo(mixed).isFile(), mix.message() + QString::fromUtf8(QJsonDocument::fromVariant(mix.rows()).toJson()));
    MediaProcessingController replace(nullptr, ffmpeg); const QString replaced = QDir(root).filePath("replaced.mp4");
    const auto replacement = QVariantList{QVariantMap{{"path", red}, {"audioPath", audio2}}};
    require(replace.prepare(replacement, QVariantMap{{"operation", "replaceAudio"}, {"outputDirectory", root}, {"destination", replaced}}).value("ok").toBool(), "replace plan");
    replace.setAcknowledged(true); require(replace.start(), replace.message()); waitFor(replace);
    require(replace.status() == "completed" && QFileInfo(replaced).isFile(), replace.message() + QString::fromUtf8(QJsonDocument::fromVariant(replace.rows()).toJson()));
}
}

int main(int argc, char** argv)
{
    QCoreApplication application(argc, argv);
    require(application.arguments().size() == 2, QStringLiteral("expected ffmpeg path"));
    QTemporaryDir root; require(root.isValid(), QStringLiteral("temporary directory"));
    convertAndBatch(application.arguments().at(1), root.path());
    concatMixReplace(application.arguments().at(1), root.path());
    formatsAndCropValidation(application.arguments().at(1), root.path());
    cancelIndividualAndPreserveSource(application.arguments().at(1), root.path());
    std::cout << "PASS independent format conversion, batch isolation, crop validation, concat, audio mix, audio replacement, provenance and source protection\n";
    return 0;
}
