#include "../src/media/storedvideoproxysnapshot.h"
#include "../src/media/videoproxyworker.h"
#include "../src/media/videoproxystore.h"
#include "../src/media/decodedmediaprobeclient.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QUuid>
#include <iostream>
#include <source_location>
#include <stdexcept>

using namespace sceneforge::media;
namespace {
void require(bool ok, const QString& message, std::source_location at = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(at.line()) + ": " + message).toStdString()); }
QByteArray read(const QString& path)
{ QFile file(path); require(file.open(QIODevice::ReadOnly), file.errorString()); return file.readAll(); }
void write(const QString& path, const QByteArray& bytes)
{ QFile file(path); require(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(), file.errorString()); }
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
void run(const QString& worker, const QString& encoder)
{
    QTemporaryDir fixture; require(fixture.isValid(), "temporary fixture");
    const auto input = fixture.filePath("video.mkv"), catalog = fixture.filePath("catalog");
    QProcess process;
    process.start(encoder, {"-nostdin", "-v", "error", "-f", "lavfi", "-i", "testsrc2=size=640x360:rate=30000/1001", "-frames:v", "7",
        "-vf", "setsar=1,setfield=prog,setparams=range=limited:color_primaries=bt709:color_trc=bt709:colorspace=bt709",
        "-c:v", "ffv1", "-level", "3", "-pix_fmt", "yuv420p", "-color_range", "tv", "-colorspace", "bt709",
        "-color_primaries", "bt709", "-color_trc", "bt709", "-chroma_sample_location", "left", "-threads", "2", input});
    require(process.waitForFinished(30000) && process.exitCode() == 0, QString::fromUtf8(process.readAllStandardError()));
    const auto original = read(input); std::atomic_bool cancelled{false}; QString error;
    const DecodedProbeRequest request{input, QString::fromLatin1(QCryptographicHash::hash(original, QCryptographicHash::Sha256).toHex()), original.size(), 0};
    DecodedStreamProbe source; require(probeMediaInWorker(worker, request, cancelled, &source, &error), error);
    const auto digest = videoProxyGeneratorDigest(worker, cancelled, &error); require(!digest.isEmpty(), error);
    GeneratedVideoProxy generated; require(generated.prepare(worker, request, source, 320, digest, cancelled, &error), error);
    VideoProxyPlan plan; require(makeVideoProxyPlan(source, 320, &plan, &error), error);
    VideoProxyRecord record{id(), id(), QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs), digest, source, generated.probe(), plan};
    StoredVideoProxySnapshot absent;
    require(!absent.prepare(catalog, record.assetId, source, worker, cancelled, &error) && absent.path().isEmpty(), "missing proxy became readable");
    require(saveVideoProxy(catalog, record, generated.path(), cancelled, &error), error);
    const auto stored = storedVideoProxyPath(catalog, record); const auto bytes = read(stored);
    require(!absent.prepare(catalog, record.assetId, source, worker, cancelled, &error, record.proxy.fileSize - 1)
        && absent.path().isEmpty(), "proxy exceeded remaining temporary budget");
    QString ownedPath;
    {
        StoredVideoProxySnapshot snapshot;
        require(snapshot.prepare(catalog, record.assetId, source, worker, cancelled, &error) && snapshot.verify(cancelled, &error), error);
        ownedPath = snapshot.path(); require(ownedPath != stored && read(ownedPath) == bytes, "renderer received catalog file instead of owned copy");
        require(!snapshot.prepare(catalog, record.assetId, source, worker, cancelled, &error) && snapshot.path() == ownedPath, "snapshot rebound after use");
        auto damaged = bytes; damaged[damaged.size() - 1] = damaged.back() ^ 1;
        write(ownedPath, damaged); require(!snapshot.verify(cancelled, &error) && read(stored) == bytes, "mutated private proxy certified or changed catalog");
        write(ownedPath, bytes); require(snapshot.verify(cancelled, &error), error);
        write(stored, damaged); require(!snapshot.verify(cancelled, &error) && read(ownedPath) == bytes, "catalog mutation not noticed or leaked into private copy");
        write(stored, bytes); require(snapshot.verify(cancelled, &error), error);
        cancelled.store(true); require(!snapshot.verify(cancelled, &error), "cancelled verification succeeded"); cancelled.store(false);
        VideoProxyRecord replacement = record; replacement.id = id();
        require(saveVideoProxy(catalog, replacement, generated.path(), cancelled, &error) && !snapshot.verify(cancelled, &error), "replaced registration accepted by old snapshot");
    }
    require(!QFileInfo::exists(ownedPath) && read(stored) == bytes, "private proxy leaked or persistent proxy removed");
    StoredVideoProxySnapshot wrong; auto changedSource = source; changedSource.sha256 = QString(64, 'f');
    require(!wrong.prepare(catalog, record.assetId, changedSource, worker, cancelled, &error) && wrong.path().isEmpty(), "wrong original proxy accepted");
    auto changedRecord = record; changedRecord.id = id(); changedRecord.generatorDigest = QString(64, 'a');
    require(saveVideoProxy(catalog, changedRecord, generated.path(), cancelled, &error), error);
    require(!wrong.prepare(catalog, record.assetId, source, worker, cancelled, &error) && wrong.path().isEmpty(), "wrong generation components accepted");
    require(read(input) == original, "original changed");
    std::cout << "PASS actual fractional-rate proxy private reading, full decode correspondence, tamper isolation, current registration/component checks, cancellation and owned cleanup\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication application(argc, argv);
    try { require(application.arguments().size() == 3, "expected worker and ffmpeg"); run(application.arguments()[1], application.arguments()[2]); return 0; }
    catch (const std::exception& error) { std::cerr << "FAIL " << error.what() << '\n'; return 1; }
}
