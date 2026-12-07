#include "proxycatalogchecks.h"
#include "proxycatalog.h"
#include "quadprobevideo.h"
#include "screensession.h"
#include "screencontroller.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QThread>
#include <iostream>
#include <functional>

namespace sceneforge::probe {
namespace {
QByteArray read(const QString& path)
{
    QFile file(path); require(file.open(QIODevice::ReadOnly), "fixture read failed"); return file.readAll();
}
void write(const QString& path, const QByteArray& bytes)
{
    QSaveFile file(path);
    require(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit(), "fixture atomic write failed");
}
template<typename F> void rejects(F operation, const char* reason)
{
    bool rejected = false;
    try { operation(); } catch (const std::exception&) { rejected = true; }
    require(rejected, reason);
}
void markers(const QByteArray& pixels, const PlaybackLayout& layout, int frame)
{
    require(pixels.size() == 640 * 360 * 4, "proxy graph returned no actual picture");
    const int local = frame % layout.cycleEnd;
    const bool gap = local >= layout.firstEnd && local < layout.secondStart;
    const int sourceFrame = local < layout.firstEnd ? local + 5 : local - layout.secondStart + 9;
    for (int track = 0; track < 4; ++track) for (int bit = 0; bit < 10; ++bit) {
        const int x = (track % 2) * 320 + bit * 32 + 16, y = (track / 2) * 180 + 90;
        const auto red = static_cast<unsigned char>(pixels[(y * 640 + x) * 4]);
        require(gap ? red <= 8 : (red > 128) == (((track * 128 + sourceFrame) >> bit) & 1),
                "persistent proxy mapping selected the wrong source or trimmed frame");
    }
}
template<typename F> void waitUntil(F done)
{
    QElapsedTimer timer; timer.start();
    while (!done() && timer.elapsed() < 15000) { QCoreApplication::processEvents(); QThread::msleep(5); }
    require(done(), "proxy session deadline");
}
}
void checkProxyCatalog()
{
    const auto realPath = QDir::current().filePath("fixtures/quad-proxy-catalog.json");
    const auto originalCatalog = ProxyCatalog::read(realPath);
    originalCatalog->verify(true);
    const auto originalBytes = read(realPath);
    const auto caches = [] { return QDir(QDir::tempPath()).entryList({"sceneforge-proxy-probe-*"}, QDir::Dirs | QDir::NoDotAndDotDot); };
    const auto before = caches();
    QTemporaryDir sandbox; require(sandbox.isValid(), "proxy test directory missing");
    const auto path = sandbox.filePath(QStringLiteral("代理关联.json"));
    write(path, originalBytes);
    for (const auto& source : originalCatalog->sources()) for (const auto& file : {source.original, source.proxy})
        require(QFile::copy(originalCatalog->path(file), sandbox.filePath(file.name)), "copy isolated proxy fixture failed");
    const auto catalog = ProxyCatalog::read(path);
    require(catalog->evidence() == originalCatalog->evidence() && ProxyCatalog::read(path)->evidence() == catalog->evidence(),
            "catalog relocation/reopen changed stable source identities");
    PlaybackLayout layout(60000, 1, VideoSourceSet::QuadProxy); layout.proxyCatalog = catalog;
    for (const auto mode : {VideoSourceSet::QuadOriginal, VideoSourceSet::QuadProxy}) {
        layout.sourceSet = mode; QuadProbeVideo graph(layout);
        for (int frame : {0, 58, 59, 61, 62, 90, 127, 1}) markers(graph.rgbaFrame(frame), layout, frame);
        catalog->verify(mode == VideoSourceSet::QuadProxy);
    }
    std::cout << "PASS persisted/reopened/relocated identity with actual four-source original/proxy trim and gap frames\n";
    layout.sourceSet = VideoSourceSet::QuadProxy;
    const auto sourceFile = catalog->path(catalog->sources()[0].original);
    const auto proxyFile = catalog->path(catalog->sources()[0].proxy);
    for (const auto& target : {sourceFile, proxyFile}) {
        const auto bytes = read(target); auto tampered = bytes; tampered[tampered.size() - 1] ^= 1;
        write(target, tampered);
        rejects([&] { QuadProbeVideo graph(layout); }, "same-size modified original/proxy accepted");
        write(target, bytes);
        require(QFile::remove(target), "remove isolated source fixture failed");
        rejects([&] { QuadProbeVideo graph(layout); }, "missing original/proxy silently fell back");
        write(target, bytes); catalog->verify(true);
        { QuadProbeVideo recovered(layout); markers(recovered.rgbaFrame(62), layout, 62); }
    }
    const auto proxyBytes = read(proxyFile);
    require(QFile::remove(proxyFile), "remove isolated proxy for original-only selection failed");
    layout.sourceSet = VideoSourceSet::QuadOriginal;
    { QuadProbeVideo originalOnly(layout); markers(originalOnly.rgbaFrame(90), layout, 90); }
    write(proxyFile, proxyBytes); layout.sourceSet = VideoSourceSet::QuadProxy;
    {
        QuadProbeVideo sealed(layout);
        auto changed = proxyBytes; changed[changed.size() - 1] ^= 1; write(proxyFile, changed);
        markers(sealed.rgbaFrame(62), layout, 62);
        rejects([&] { catalog->verify(true); }, "end-of-read verification accepted changed proxy");
        write(proxyFile, proxyBytes);
    }
    {
        // 真正启动设备播放后替换原件；图像来自快照，但本次完成结果必须撤回。
        ScreenSession session(layout, 0, false);
        waitUntil([&] { return session.snapshot().frame >= 2 || session.snapshot().finished; });
        require(!session.snapshot().finished, "proxy session stopped before mutation point");
        const auto bytes = read(sourceFile); auto changed = bytes; changed[changed.size() - 1] ^= 1;
        write(sourceFile, changed);
        waitUntil([&] { return session.snapshot().finished; });
        require(!session.snapshot().success && !session.snapshot().error.isEmpty(), "changed source produced a successful device result");
        write(sourceFile, bytes);
    }
    {
        ScreenSession recovered(layout, 0, false);
        waitUntil([&] { return recovered.snapshot().finished; });
        require(recovered.snapshot().success, "recovered proxy session failed: " + recovered.snapshot().error.toStdString());
    }
    std::atomic_bool cancelled(true);
    rejects([&] { ProxyMediaSnapshot stopped(*catalog, true, &cancelled); }, "pre-cancelled snapshot read sources");
    std::cout << "PASS missing/modified source rejection, explicit original recovery, sealed decode and device completion verification\n";
    {
        ScreenFrame picture;
        ScreenController controller(60000, 1, VideoSourceSet::QuadOriginal, catalog);
        controller.attach(&picture); controller.seek(62);
        waitUntil([&] { return controller.paused() || !controller.error().isEmpty(); });
        require(controller.paused() && picture.frame() == 62, "controller did not show the original at the requested paused frame");
        auto changed = proxyBytes; changed[changed.size() - 1] ^= 1; write(proxyFile, changed);
        controller.toggleProxy();
        require(picture.frame() == -1, "proxy switch kept a picture from the old source");
        waitUntil([&] { return !controller.busy() && !controller.error().isEmpty(); });
        require(picture.frame() == -1 && controller.frame() == -1, "failed proxy verification republished an old picture");
        write(proxyFile, proxyBytes); controller.toggleProxy();
        waitUntil([&] { return controller.paused() || !controller.error().isEmpty(); });
        require(controller.paused() && !controller.usingProxy() && picture.frame() == 62,
                "original recovery after proxy failure lost the selected frame");
        controller.toggleProxy();
        waitUntil([&] { return controller.paused() || !controller.error().isEmpty(); });
        require(controller.paused() && controller.usingProxy() && picture.frame() == 62, "repaired proxy failed to return at the same frame");
        controller.stop(); waitUntil([&] { return !controller.busy(); });
        require(picture.frame() == -1, "stopped controller retained proxy picture");
    }
    std::cout << "PASS controller source-switch failure clears old picture, repaired proxy resumes the same paused frame\n";

    const auto base = QJsonDocument::fromJson(originalBytes).object();
    const auto mutate = [&](const std::function<void(QJsonObject&)>& change) {
        auto invalid = base; change(invalid); write(path, QJsonDocument(invalid).toJson());
        rejects([&] { ProxyCatalog::read(path); }, "malformed proxy association accepted");
        write(path, originalBytes);
    };
    mutate([](auto& value) { value.insert("schema", 2); });
    mutate([](auto& value) { value.insert("mapping", "unverified-vfr"); });
    mutate([](auto& value) { auto tracks = value["tracks"].toArray(); tracks[1] = tracks[0]; value["tracks"] = tracks; });
    mutate([](auto& value) { auto sources = value["sources"].toArray(); sources[1] = sources[0]; value["sources"] = sources; });
    for (const auto& key : {"sourceId", "sourceRevision", "timingSha256"}) mutate([&](auto& value) {
        auto sources = value["sources"].toArray(); auto source = sources[0].toObject(), proxy = source["proxy"].toObject();
        proxy[key] = "unrelated"; source["proxy"] = proxy; sources[0] = source; value["sources"] = sources;
    });
    for (const auto& name : {QStringLiteral("../outside.mp4"), QStringLiteral("C:/outside.mp4"), QStringLiteral("file:stream"),
                            QStringLiteral("quad-proxy-0.mp4."), QStringLiteral("quad-proxy-0.mp4 ")}) mutate([&](auto& value) {
        auto sources = value["sources"].toArray(); auto source = sources[0].toObject(), file = source["file"].toObject();
        file["name"] = name; source["file"] = file; sources[0] = source; value["sources"] = sources;
    });
    mutate([](auto& value) {
        auto sources = value["sources"].toArray(); auto source = sources[0].toObject(), timing = source["timing"].toObject();
        timing["frames"] = 89; source["timing"] = timing; sources[0] = source; value["sources"] = sources;
    });
    write(path, "{\"schema\":1,"); rejects([&] { ProxyCatalog::read(path); }, "truncated catalog accepted"); write(path, originalBytes);
    auto reordered = base; auto sources = base["sources"].toArray(); auto first = sources.takeAt(0); sources.append(first);
    reordered["sources"] = sources; write(path, QJsonDocument(reordered).toJson());
    rejects([&] { catalog->verify(true); }, "running snapshot silently adopted another manifest");
    layout.proxyCatalog = ProxyCatalog::read(path);
    { QuadProbeVideo reorderedGraph(layout); markers(reorderedGraph.rgbaFrame(62), layout, 62); }
    require(layout.proxyCatalog->sources()[0].id == catalog->sources()[0].id, "track identity depended on asset list order");
    write(path, originalBytes); layout.proxyCatalog = catalog;
    originalCatalog->verify(true);
    require(read(realPath) == originalBytes && caches() == before, "source catalog changed or temporary preview snapshots leaked");
    std::cout << "PASS stale manifest, duplicate identity, wrong parent/timing, unsafe paths, parse failure and cleanup\n";
}
} // 命名空间 sceneforge::probe
