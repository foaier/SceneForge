#include "../src/media/videoproxycontroller.h"
#include "../src/media/videoproxyworker.h"
#include "../src/project/projectcontroller.h"
#include "../src/project/projectpackageservice.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonDocument>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>
#include <functional>
#include <iostream>
#include <source_location>
#include <stdexcept>

using namespace sceneforge;
namespace {
void require(bool ok, const QString& message, std::source_location at = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(at.line()) + ": " + message).toStdString()); }
QByteArray read(const QString& path)
{ QFile file(path); require(file.open(QIODevice::ReadOnly), file.errorString()); return file.readAll(); }
void write(const QString& path, const QByteArray& bytes)
{ QFile file(path); require(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(), file.errorString()); }
void waitFor(const std::function<bool()>& done)
{
    QElapsedTimer time; time.start();
    while (!done() && time.elapsed() < 60000) { QCoreApplication::processEvents(QEventLoop::AllEvents, 10); QThread::msleep(2); }
    require(done(), "asynchronous deadline");
}
void workflow(const QString& worker, const QString& encoder)
{
    QTemporaryDir directory; require(directory.isValid(), "test root");
    const auto original = directory.filePath("multiple.mkv");
    QProcess ffmpeg;
    ffmpeg.start(encoder, {"-nostdin", "-v", "error", "-f", "lavfi", "-i", "anullsrc=r=48000:cl=stereo",
        "-f", "lavfi", "-i", "testsrc2=size=640x360:rate=25", "-map", "0:a", "-map", "1:v", "-t", "0.2",
        "-vf", "setsar=1,setfield=prog,setparams=range=limited:color_primaries=bt709:color_trc=bt709:colorspace=bt709",
        "-c:a", "pcm_s16le", "-c:v", "ffv1", "-level", "3", "-pix_fmt", "yuv420p", "-color_range", "tv", "-colorspace", "bt709",
        "-color_primaries", "bt709", "-color_trc", "bt709", "-chroma_sample_location", "left", "-threads", "2", original});
    require(ffmpeg.waitForFinished(30000) && ffmpeg.exitCode() == 0, QString::fromUtf8(ffmpeg.readAllStandardError()));
    project::ProjectController projects; media::VideoProxyController proxies(&projects, nullptr, worker);
    require(projects.setLibraryRoot(directory.filePath("projects")) && projects.createProject("Proxy workflow", {}, "series")
        && projects.createScene() && projects.createShot(projects.scenes()[0].toMap()["id"].toString()), projects.errorMessage());
    const auto shot = projects.shots()[0].toMap()["id"].toString();
    require(projects.importShotMediaAsset(shot, "video", QUrl::fromLocalFile(original), "video_reference"), projects.errorMessage());
    const auto asset = projects.mediaAssets()[0].toMap(); const auto assetId = asset["id"].toString();
    const auto version = projects.createEditSequence(projects.editSequenceSnapshot(), "Original", "中文", 25, 1, 320, 180);
    require(!version.isEmpty(), projects.errorMessage());
    const auto baseline = projects.editSequenceSnapshot(version), history = projects.editSequenceHistory(baseline);
    const auto root = media::projectVideoProxyRoot(projects.currentProjectPath());
    const auto manifest = QDir(root).filePath(assetId + ".1.json");
    const auto check = [&](const QVariantMap& state = QVariantMap{}) {
        require(proxies.inspect(state.isEmpty() ? baseline : state, assetId, -1, 320), proxies.message());
        require(!proxies.inspect(baseline, assetId, -1, 320), "overlapping proxy work");
        waitFor([&] { return !proxies.busy(); });
        require(proxies.status() == "review", proxies.message());
    };
    check();
    require(proxies.report()["state"] == "missing" && proxies.report()["streamIndex"] == 1 && proxies.streams().size() == 2
        && !QFileInfo::exists(root) && projects.editSequenceSnapshot(version) == baseline, "read-only plan selected wrong stream or wrote content");
    require(!proxies.generate(false) && !QFileInfo::exists(root), "unconfirmed generation");
    check(); require(proxies.generate(true), proxies.message()); waitFor([&] { return !proxies.busy(); });
    require(proxies.status() == "review" && proxies.report()["state"] == "ready" && !projects.audioIoBusy(), proxies.message());
    const auto manifestBytes = read(manifest); media::VideoProxyRecord record; QString error; std::atomic_bool cancelled{false};
    require(media::loadVideoProxyRecord(root, assetId, 1, &record, &error) == media::VideoProxyStoreState::Registered
        && media::verifyStoredVideoProxy(root, record, cancelled, &error), error);
    require(record.source.streamIndex == 1 && record.proxy.streamIndex == 0 && record.proxy.width == 320 && record.proxy.height == 180
        && record.generatorDigest == media::videoProxyGeneratorDigest(worker, cancelled, &error), "actual source/stream/generator correspondence");
    require(projects.editSequenceSnapshot(version) == baseline && projects.editSequenceHistory(baseline) == history, "proxy changed timeline/history");
    check(); require(proxies.generate(true), proxies.message()); proxies.cancel(); waitFor([&] { return !proxies.busy(); });
    require(proxies.status() == "cancelled" && read(manifest) == manifestBytes && !projects.audioIoBusy(), "cancel changed current proxy");
    const auto payload = media::storedVideoProxyPath(root, record), backup = directory.filePath("proxy-backup.mkv");
    const auto bytes = read(payload); write(backup, bytes); auto corrupt = bytes; corrupt[corrupt.size() - 1] = corrupt.back() ^ 1; write(payload, corrupt);
    check(); require(proxies.report()["state"] == "payload_invalid" && !proxies.report()["canReconnect"].toBool(), "corrupt proxy certified");
    require(QFile::remove(payload), "remove owned corrupt fixture");
    check(); require(proxies.report()["state"] == "payload_missing" && proxies.report()["canReconnect"].toBool(), "missing proxy not reconnectable");
    require(proxies.reconnect(QUrl::fromLocalFile(original), true), proxies.message()); waitFor([&] { return !proxies.busy(); });
    require(proxies.status() == "failed" && !QFileInfo::exists(payload) && read(manifest) == manifestBytes, "wrong reconnect accepted");
    check(); require(proxies.reconnect(QUrl::fromLocalFile(backup), true), proxies.message()); waitFor([&] { return !proxies.busy(); });
    require(proxies.status() == "review" && proxies.report()["state"] == "ready" && read(payload) == bytes, proxies.message());
    check(); require(projects.renameEditSequence(baseline, "New revision"), projects.errorMessage());
    require(proxies.status() == "stale" && !proxies.generate(true) && read(manifest) == manifestBytes, "stale confirmation writes");
    const auto current = projects.editSequenceSnapshot(version); check(current);
    require(proxies.inspect(current, assetId, 0, 320), proxies.message()); waitFor([&] { return !proxies.busy(); });
    require(proxies.status() == "failed" && read(manifest) == manifestBytes, "audio stream used for video proxy");
    check(current); proxies.reset(); require(!proxies.generate(true), "reset retained confirmation");
    check(current);
    project::ProjectInfo info; project::ProjectDraft draft; require(projects.captureEditSequence(current, &info, &draft, &error), error);
    const auto sourcePath = QDir(info.path).filePath(draft.mediaAssets[0].relativePath); const auto sourceBytes = read(sourcePath);
    auto changed = sourceBytes; changed[changed.size() - 1] = changed.back() ^ 1; write(sourcePath, changed);
    require(proxies.generate(true), proxies.message()); waitFor([&] { return !proxies.busy(); });
    require(proxies.status() == "failed" && read(manifest) == manifestBytes && read(payload) == bytes, "changed source replaced proxy");
    write(sourcePath, sourceBytes);
    check(current); require(projects.closeProject() && projects.openProject(info.path), projects.errorMessage());
    require(proxies.status() == "stale" && !proxies.generate(true), "old session can publish");
    check(projects.editSequenceSnapshot(version)); require(proxies.report()["state"] == "ready", "proxy unavailable after reopen");
    const auto cleanupBaseline = projects.editSequenceSnapshot(version), cleanupHistory = projects.editSequenceHistory(cleanupBaseline);
    require(proxies.generate(true), proxies.message()); waitFor([&] { return !proxies.busy(); });
    require(proxies.status() == "review", proxies.message());
    const auto inspectCleanup = [&] {
        require(proxies.inspectCleanup(cleanupBaseline), proxies.message()); waitFor([&] { return !proxies.busy(); });
        require(proxies.status() == "cleanup_review" && proxies.report()["entries"] == 1, proxies.message());
    };
    inspectCleanup(); require(!proxies.clean(false) && QFileInfo::exists(payload), "unconfirmed cleanup removed old proxy");
    require(proxies.inspectCleanup(cleanupBaseline), proxies.message()); proxies.cancel(); waitFor([&] { return !proxies.busy(); });
    require(proxies.status() == "cancelled" && !projects.audioIoBusy() && QFileInfo::exists(payload), "cancelled inspection removed old proxy");
    inspectCleanup(); proxies.reset(); require(!proxies.clean(true) && QFileInfo::exists(payload), "closed review grants cleanup permission");
    inspectCleanup(); require(proxies.clean(true), proxies.message()); waitFor([&] { return !proxies.busy(); });
    require(proxies.status() == "cleanup_completed" && proxies.report()["removedFiles"] == 2
        && proxies.report()["removedBytes"].toLongLong() == record.proxy.fileSize && !QFileInfo::exists(payload)
        && !projects.audioIoBusy() && projects.editSequenceSnapshot(version) == cleanupBaseline
        && projects.editSequenceHistory(cleanupBaseline) == cleanupHistory, "cleanup changed history or misreported completion");
    check(cleanupBaseline); require(proxies.report()["state"] == "ready", "cleanup invalidated current proxy");
    require(read(original) == sourceBytes, "original modified");
    require(projects.closeProject(), projects.errorMessage()); project::ProjectInfo restored;
    const auto package = directory.filePath("proxy.sfpackage");
    require(project::ProjectPackageService::createPackage(info, package, project::ProjectPackageContents{}, &error)
        && project::ProjectPackageService::restorePackage(package, directory.path(), &restored, &error), error);
    require(!QFileInfo::exists(QDir(restored.path).filePath("temp/video-proxies-v1"))
        && read(QDir(restored.path).filePath(draft.mediaAssets[0].relativePath)) == sourceBytes, "package carried proxy or lost original");
    std::cout << "PASS actual multi-stream proxy plan/confirmation/generation, source and component identity, cancellation, corrupt/missing/reconnect, history isolation and stale sessions\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication application(argc, argv); QCoreApplication::setOrganizationName("SceneForgeTests"); QCoreApplication::setApplicationName("VideoProxyWorkflow");
    QTemporaryDir settings; QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    try { require(application.arguments().size() == 3, "expected worker and ffmpeg"); workflow(application.arguments()[1], application.arguments()[2]); return 0; }
    catch (const std::exception& error) { std::cerr << "FAIL " << error.what() << '\n'; return 1; }
}
