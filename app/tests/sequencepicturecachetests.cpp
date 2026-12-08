#include "../src/media/sequencepicturecache.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QLockFile>
#include <QTemporaryDir>
#include <QUuid>
#include <iostream>
#include <chrono>
#include <source_location>
#include <stdexcept>
#include <thread>

using namespace sceneforge::media;
namespace {
void require(bool ok, const QString& message, std::source_location at = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(at.line()) + ": " + message).toStdString()); }
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
void write(const QString& path, const QByteArray& bytes)
{ QFile file(path); require(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(), "write fixture"); }
QByteArray read(const QString& path)
{ QFile file(path); require(file.open(QIODevice::ReadOnly), "read fixture"); return file.readAll(); }
void exercise()
{
    QTemporaryDir root; std::atomic_bool cancelled{false}; QString error;
    SequencePictureRequest request; auto& sequence = request.snapshot.sequence;
    sequence.sequenceId = id(); sequence.versionId = id(); sequence.revisionId = id(); sequence.episodeId = id();
    sequence.name = "缓存验证"; sequence.language = "中文"; sequence.width = 32; sequence.height = 32; sequence.frameRate = {25, 1};
    request.snapshot.contextDigest = QByteArray(32, 'c'); request.firstFrame = 0; request.endFrame = 2;
    SequencePictureCacheOptions options; options.root = root.filePath("cache"); options.rendererDigest = QByteArray(32, 'r');
    const auto key = sequencePictureCacheKey(request, options.rendererDigest); require(key.size() == 32, "key");
    const QByteArray pixels(32 * 32 * 8 * 2, 'a');
    const auto hash = [](const QByteArray& data) { return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex()); };
    SequencePictureReceipt receipt{0, 2, pixels.size(), 32, 32, hash(pixels), {hash(pixels.first(pixels.size() / 2)), hash(pixels.last(pixels.size() / 2))}};
    const auto input = root.filePath("input.rgba64"), output = root.filePath("output.rgba64"); write(input, pixels);
    require(restoreSequencePictures(options, key, request, output, cancelled, &receipt) == SequenceCacheRead::Miss, "initial miss");
    require(storeSequencePictures(options, key, request, input, receipt, cancelled), "store");
    const auto cached = QDir(options.root).filePath(QString::fromLatin1(key.toHex()) + ".sgpreview");
    const auto pristine = read(cached);
    SequencePictureReceipt loaded;
    require(restoreSequencePictures(options, key, request, output, cancelled, &loaded) == SequenceCacheRead::Hit && read(output) == pixels, "roundtrip");
    require(restoreSequencePictures(options, key, request, output, cancelled, &loaded) == SequenceCacheRead::Unavailable && read(output) == pixels, "existing destination overwritten");
    QFile::remove(output);
    auto altered = pristine; altered[altered.size() - 1] ^= 1; write(cached, altered);
    require(restoreSequencePictures(options, key, request, output, cancelled, &loaded) == SequenceCacheRead::Damaged && !QFileInfo::exists(output), "corrupt frame published");
    require(storeSequencePictures(options, key, request, input, receipt, cancelled) && read(cached) == pristine, "corrupt frame not rebuilt");
    auto badReceipt = receipt; badReceipt.frameSha256[0] = QString(64, 'f');
    require(!storeSequencePictures(options, key, request, input, badReceipt, cancelled) && read(cached) == pristine, "failed save replaced good cache");
    cancelled = true;
    require(!storeSequencePictures(options, key, request, input, receipt, cancelled) && read(cached) == pristine, "cancelled save replaced cache");
    require(restoreSequencePictures(options, key, request, output, cancelled, &loaded) != SequenceCacheRead::Hit && !QFileInfo::exists(output), "cancelled restore");
    cancelled = false;
    {
        QLockFile lock(QDir(options.root).filePath("cache.lock")); require(lock.tryLock(), "fixture lock");
        require(restoreSequencePictures(options, key, request, output, cancelled, &loaded) == SequenceCacheRead::Unavailable, "busy cache read");
        require(!clearSequencePictureCache(options.root, &error) && QFileInfo::exists(cached), "busy cache cleared");
    }
    const auto originalKey = key; const auto oldRequest = request;
    {
        // 字体随本机安装变化，不能用仅含字体名称的旧缓存替代重新绘制。
        auto graphics = request;
        sceneforge::project::SequenceGraphicClip title;
        title.id = id(); title.name = "片头"; title.text = "SceneForge"; title.fontFamily = "Microsoft YaHei";
        title.start = {0, 1}; title.end = {1, 1};
        graphics.snapshot.sequence.graphicTracks = {{id(), "标题", true, {title}}};
        require(sequencePictureCacheKey(graphics, options.rendererDigest).isEmpty(), "visible title reused persistent font cache");
        graphics.snapshot.sequence.graphicTracks[0].visible = false;
        require(sequencePictureCacheKey(graphics, options.rendererDigest).size() == 32, "hidden title unnecessarily disabled cache");
        auto& shape = graphics.snapshot.sequence.graphicTracks[0].clips[0];
        shape.kind = "rectangle"; shape.text.clear(); shape.fontFamily.clear();
        graphics.snapshot.sequence.graphicTracks[0].visible = true;
        const auto shapeKey = sequencePictureCacheKey(graphics, options.rendererDigest);
        require(shapeKey.size() == 32 && shapeKey != originalKey, "shape content missing from cache identity");
        shape.color = "#FFFF0000";
        require(sequencePictureCacheKey(graphics, options.rendererDigest) != shapeKey, "shape appearance ignored by cache");
    }
    sequence.revisionId = id(); require(sequencePictureCacheKey(request, options.rendererDigest) != originalKey, "revision ignored");
    request = oldRequest; request.displaySize = {16, 16}; require(sequencePictureCacheKey(request, options.rendererDigest) != originalKey, "display ignored");
    request = oldRequest; request.firstFrame = 1; require(sequencePictureCacheKey(request, options.rendererDigest) != originalKey, "range ignored");
    require(restoreSequencePictures(options, originalKey, request, output, cancelled, &loaded) == SequenceCacheRead::Unavailable,
        "old key accepted for different request");
    request = oldRequest; request.snapshot.contextDigest[0] = 'x'; require(sequencePictureCacheKey(request, options.rendererDigest) != originalKey, "source context ignored");
    request = oldRequest; require(sequencePictureCacheKey(request, QByteArray(32, 's')) != originalKey, "renderer ignored");
    options.maximumBytes = pristine.size() + 1024;
    request.snapshot.sequence.revisionId = id(); const auto nextKey = sequencePictureCacheKey(request, options.rendererDigest);
    require(storeSequencePictures(options, nextKey, request, input, receipt, cancelled), "bounded new save");
    require(!QFileInfo::exists(cached), "old entry not evicted");
    write(root.filePath("cache/unknown.txt"), "retain");
    write(root.filePath("cache/" + QString(64, 'a') + ".sgpreview"), "unknown bytes");
    require(clearSequencePictureCache(options.root, &error), error);
    require(read(root.filePath("cache/unknown.txt")) == "retain" && read(root.filePath("cache/" + QString(64, 'a') + ".sgpreview")) == "unknown bytes", "unowned data deleted");
    options.maximumBytes = 100; require(!storeSequencePictures(options, nextKey, request, input, receipt, cancelled), "budget exceeded");
    const auto unsafe = root.filePath("foreign"); QDir().mkpath(unsafe); write(QDir(unsafe).filePath("retain"), "safe"); options.root = unsafe;
    require(!storeSequencePictures(options, nextKey, request, input, receipt, cancelled) && !clearSequencePictureCache(unsafe, &error), "unowned root adopted");
    require(read(QDir(unsafe).filePath("retain")) == "safe", "foreign data changed");
    const auto componentRoot = root.filePath("components"); QDir().mkpath(componentRoot);
    const auto worker = QDir(componentRoot).filePath("worker.exe"); write(worker, "fixture executable");
    const auto module = QDir(componentRoot).filePath("color.dll"); write(module, "first");
    const auto renderer = sequenceRendererDigest(worker, cancelled); require(renderer.size() == 32, "renderer digest");
    write(module, "other"); require(sequenceRendererDigest(worker, cancelled) != renderer, "same-size runtime change ignored");
    QFile::remove(module); require(sequenceRendererDigest(worker, cancelled) != renderer, "missing runtime ignored");
    cancelled = true; require(sequenceRendererDigest(worker, cancelled).isEmpty(), "cancelled digest");
}
void interruptedCopies()
{
    QTemporaryDir root; std::atomic_bool cancelled{false}, observed{false};
    SequencePictureRequest request; auto& s = request.snapshot.sequence;
    s.sequenceId = id(); s.versionId = id(); s.revisionId = id(); s.episodeId = id();
    s.name = "中途取消"; s.language = "中文"; s.width = 512; s.height = 512; s.frameRate = {25, 1};
    request.snapshot.contextDigest = QByteArray(32, 't'); request.endFrame = 64;
    SequencePictureCacheOptions options; options.root = root.filePath("cache"); options.rendererDigest = QByteArray(32, 'u');
    const auto key = sequencePictureCacheKey(request, options.rendererDigest);
    const QByteArray frame(512 * 512 * 8, 'p'); QCryptographicHash whole(QCryptographicHash::Sha256);
    const auto part = QString::fromLatin1(QCryptographicHash::hash(frame, QCryptographicHash::Sha256).toHex());
    const auto inputPath = root.filePath("input.rgba64"); QFile input(inputPath); require(input.open(QIODevice::WriteOnly), "large fixture");
    SequencePictureReceipt receipt; receipt.width = 512; receipt.height = 512; receipt.frameCount = 64; receipt.byteCount = frame.size() * 64;
    for (int i = 0; i < 64; ++i) { require(input.write(frame) == frame.size(), "large frame write"); whole.addData(frame); receipt.frameSha256.append(part); }
    input.close(); receipt.sha256 = QString::fromLatin1(whole.result().toHex());
    require(storeSequencePictures(options, key, request, inputPath, receipt, cancelled), "large cache");
    const auto target = QDir(options.root).filePath(QString::fromLatin1(key.toHex()) + ".sgpreview");
    const auto size = QFileInfo(target).size(); const auto output = root.filePath("restored.rgba64");
    {
        std::jthread observer([&](std::stop_token stop) {
            while (!stop.stop_requested()) {
                if (QFileInfo(output).size() > 0) { observed = true; cancelled = true; return; }
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        });
        SequencePictureReceipt restored;
        const auto status = restoreSequencePictures(options, key, request, output, cancelled, &restored);
        observer.request_stop(); observer.join();
        require(observed && status != SequenceCacheRead::Hit && !QFileInfo::exists(output), "in-flight restore published partial output");
        require(QFileInfo(target).size() == size, "restore cancellation damaged retained cache");
    }
    cancelled = false; observed = false;
    {
        QStringList observedNames;
        std::jthread observer([&](std::stop_token stop) {
            while (!stop.stop_requested()) {
                const auto entries = QDir(options.root).entryInfoList(QDir::Files | QDir::Hidden);
                for (const auto& entry : entries) {
                    if (!observedNames.contains(entry.fileName())) observedNames.append(entry.fileName());
                    if (entry.absoluteFilePath() == target) continue;
                    // QSaveFile 的 Windows 暂存句柄不允许外部读取；以新暂存文件已创建为写入开始的可观察边界。
                    if (entry.fileName().startsWith(QFileInfo(target).fileName() + '.')) { observed = true; cancelled = true; return; }
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        });
        const bool saved = storeSequencePictures(options, key, request, inputPath, receipt, cancelled);
        observer.request_stop(); observer.join();
        require(observed && !saved && QFileInfo(target).size() == size,
            QString("in-flight save: observed=%1 saved=%2 names=%3").arg(observed.load()).arg(saved).arg(observedNames.join(',')));
    }
    cancelled = false; SequencePictureReceipt restored;
    require(restoreSequencePictures(options, key, request, output, cancelled, &restored) == SequenceCacheRead::Hit, "cache unusable after interrupted save");
    std::cout << "128 MiB cache: cancel after nonempty restore and after save staging creation preserved old cache.\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    try { exercise(); interruptedCopies(); std::cout << "Cache persistence, corruption, cancellation, identity, locking, quota and ownership passed.\n"; return 0; }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
