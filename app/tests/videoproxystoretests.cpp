#include "../src/media/videoproxystore.h"
#include "../src/media/videoproxygenerator.h"
#include "../src/media/videoproxycleanup.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLockFile>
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
void write(const QString& path, const QByteArray& data)
{ QFile file(path); require(file.open(QIODevice::WriteOnly) && file.write(data) == data.size(), file.errorString()); }
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
void store(const QString& encoder)
{
    QTemporaryDir fixture; require(fixture.isValid(), "fixture directory");
    const auto original = fixture.filePath("original.mkv"), generated = fixture.filePath("generated.mkv"), root = fixture.filePath("catalog");
    QProcess ffmpeg;
    ffmpeg.start(encoder, {"-nostdin", "-v", "error", "-f", "lavfi", "-i", "testsrc2=size=640x360:rate=25", "-frames:v", "5",
        "-vf", "setsar=1,setfield=prog,setparams=range=limited:color_primaries=bt709:color_trc=bt709:colorspace=bt709",
        "-c:v", "ffv1", "-level", "3", "-pix_fmt", "yuv420p", "-color_range", "tv", "-colorspace", "bt709",
        "-color_primaries", "bt709", "-color_trc", "bt709", "-chroma_sample_location", "left", "-threads", "2", original});
    require(ffmpeg.waitForFinished(30000) && ffmpeg.exitCode() == 0, QString::fromUtf8(ffmpeg.readAllStandardError()));
    const auto bytes = read(original); std::atomic_bool cancelled{false}; QString error;
    const DecodedProbeRequest request{original, QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex()), bytes.size(), 0};
    DecodedStreamProbe source; VideoProxyResult result;
    require(probeDecodedMedia(request, cancelled, &source, &error)
        && writeVideoProxy(request, source, 320, generated, 32 * 1024 * 1024, cancelled, &result, &error), error);
    VideoProxyRecord record{id(), id(), QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs), QString(64, 'a'), source, result.proxy, result.plan};
    VideoProxyRecord loaded; const auto json = videoProxyRecordJson(record);
    require(readVideoProxyRecord(json, &loaded, &error) && videoProxyRecordJson(loaded) == json, "canonical record roundtrip");
    auto malformed = json; malformed["unknown"] = 1;
    require(!readVideoProxyRecord(malformed, &loaded, &error) && videoProxyRecordJson(loaded) == json, "unknown record fields changed output");
    malformed = json; auto plan = malformed["plan"].toObject(); plan["width"] = 320.5; malformed["plan"] = plan;
    require(!readVideoProxyRecord(malformed, &loaded, &error), "fractional proxy dimensions accepted");
    malformed = json; malformed["createdAt"] = "tomorrow";
    require(!readVideoProxyRecord(malformed, &loaded, &error), "unreadable record creation date");
    malformed = json; malformed["id"] = "../outside";
    require(!readVideoProxyRecord(malformed, &loaded, &error), "payload path injection accepted");
    require(loadVideoProxyRecord(root, record.assetId, 0, &loaded, &error) == VideoProxyStoreState::Missing && !QFileInfo::exists(root), "read created catalog");
    require(saveVideoProxy(root, record, generated, cancelled, &error), error);
    require(loadVideoProxyRecord(root, record.assetId, 0, &loaded, &error) == VideoProxyStoreState::Registered
        && videoProxyRecordJson(loaded) == json && verifyStoredVideoProxy(root, loaded, cancelled, &error), error);
    require(read(storedVideoProxyPath(root, loaded)) == read(generated) && read(original) == bytes, "stored proxy bytes or source changed");
    require(loadVideoProxyRecord(root, record.assetId, 1, &loaded, &error) == VideoProxyStoreState::Missing, "foreign stream reused");
    const auto payload = storedVideoProxyPath(root, record); const auto payloadBytes = read(payload);
    auto corrupt = payloadBytes; corrupt[corrupt.size() - 1] = corrupt.back() ^ 1; write(payload, corrupt);
    require(!verifyStoredVideoProxy(root, record, cancelled, &error) && read(payload) == corrupt, "changed proxy certified or silently overwritten");
    require(!reconnectVideoProxy(root, record, generated, cancelled, &error) && read(payload) == corrupt, "reconnect overwrote existing file");
    require(QFile::remove(payload), "remove test-owned payload");
    require(!verifyStoredVideoProxy(root, record, cancelled, &error), "missing proxy certified");
    require(!reconnectVideoProxy(root, record, original, cancelled, &error) && !QFile::exists(payload), "wrong file reconnected");
    cancelled.store(true);
    require(!reconnectVideoProxy(root, record, generated, cancelled, &error) && !QFile::exists(payload), "cancelled reconnect published");
    cancelled.store(false);
    require(reconnectVideoProxy(root, record, generated, cancelled, &error) && verifyStoredVideoProxy(root, record, cancelled, &error), error);
    VideoProxyRecord next = record; next.id = id();
    QLockFile lock(QDir(root).filePath(".catalog.lock")); lock.setStaleLockTime(0); require(lock.tryLock(), "take fixture lock");
    require(!saveVideoProxy(root, next, generated, cancelled, &error) && !QFile::exists(storedVideoProxyPath(root, next)), "concurrent catalog write allowed");
    lock.unlock();
    const auto manifest = QDir(root).filePath(record.assetId + ".0.json"); const auto oldManifest = read(manifest);
    const VideoProxySaveGuard expectedMissing{true, std::nullopt, {}};
    require(!saveVideoProxy(root, next, generated, cancelled, &error, expectedMissing) && read(manifest) == oldManifest,
        "stale missing registration replaced concurrent result");
    const VideoProxySaveGuard failedRevalidation{true, record, [](QString* failure) { *failure = "fixture source changed"; return false; }};
    require(!saveVideoProxy(root, next, generated, cancelled, &error, failedRevalidation) && read(manifest) == oldManifest
        && !QFile::exists(storedVideoProxyPath(root, next)), "failed final source revalidation published proxy");
    const auto wrong = fixture.filePath("wrong.mkv"); write(wrong, corrupt);
    require(!saveVideoProxy(root, next, wrong, cancelled, &error) && read(manifest) == oldManifest
        && !QFile::exists(storedVideoProxyPath(root, next)), "failed replacement changed existing record");
    require(saveVideoProxy(root, next, generated, cancelled, &error), error);
    const VideoProxySaveGuard stalePrevious{true, record, {}};
    auto third = next; third.id = id();
    require(!saveVideoProxy(root, third, generated, cancelled, &error, stalePrevious)
        && !QFile::exists(storedVideoProxyPath(root, third)), "old reviewed registration overwrote newer result");
    require(!verifyStoredVideoProxy(root, record, cancelled, &error)
        && verifyStoredVideoProxy(root, next, cancelled, &error), "stale record reused after replacement");
    const auto currentManifest = read(manifest); write(manifest, "corrupted");
    const auto retained = videoProxyRecordJson(loaded);
    require(loadVideoProxyRecord(root, next.assetId, 0, &loaded, &error) == VideoProxyStoreState::Invalid
        && videoProxyRecordJson(loaded) == retained && !saveVideoProxy(root, record, generated, cancelled, &error)
        && read(manifest) == "corrupted", "damaged catalog silently repaired/overwritten");
    write(manifest, currentManifest);
    const auto foreign = fixture.filePath("foreign"); require(QDir().mkpath(foreign), "foreign directory");
    write(QDir(foreign).filePath("keep.txt"), "unrelated");
    require(!saveVideoProxy(foreign, record, generated, cancelled, &error)
        && read(QDir(foreign).filePath("keep.txt")) == "unrelated", "foreign directory adopted");
    VideoProxyCleanupPlan cleanupPlan; VideoProxyCleanupResult cleanupResult;
    const auto receipt = [&](const VideoProxyRecord& value) { return QDir(root).filePath(value.id + ".proxy.json"); };
    require(read(receipt(record)) == oldManifest && read(receipt(next)) == currentManifest, "immutable ownership receipts absent");
    // 文件名与副本相似不构成归属证明；无回执的旧文件必须保留。
    const auto legacy = QDir(root).filePath(id() + ".mkv"), unknown = QDir(root).filePath("notes.txt");
    write(legacy, payloadBytes); write(unknown, "keep me");
    require(inspectVideoProxyCleanup(root, cancelled, &cleanupPlan, &error) && cleanupPlan.entries.size() == 1
        && cleanupPlan.bytes == record.proxy.fileSize && read(payload) == payloadBytes, "cleanup plan is destructive or includes active/unowned files");
    const auto upperManifest = QDir(root).filePath(QFileInfo(manifest).fileName().toUpper());
    require(QFile::rename(manifest, upperManifest), "rename fixture registration case");
    require(inspectVideoProxyCleanup(root, cancelled, &cleanupPlan, &error) && cleanupPlan.entries.size() == 1
        && cleanupPlan.entries[0].record.id == record.id, "case-renamed current registration lost protection");
    require(QFile::rename(upperManifest, manifest), "restore fixture registration case");
    require(inspectVideoProxyCleanup(root, cancelled, &cleanupPlan, &error), error);
    cancelled.store(true);
    require(!cleanVideoProxies(cleanupPlan, cancelled, &cleanupResult, &error) && cleanupResult.removedFiles == 0
        && QFileInfo::exists(payload), "cancelled cleanup removed content");
    cancelled.store(false);
    require(lock.tryLock(), "take cleanup fixture lock");
    require(!cleanVideoProxies(cleanupPlan, cancelled, &cleanupResult, &error) && QFileInfo::exists(payload), "cleanup ignored catalog lock");
    lock.unlock();
    auto forged = cleanupPlan; forged.entries[0].record = next;
    require(!cleanVideoProxies(forged, cancelled, &cleanupResult, &error) && verifyStoredVideoProxy(root, next, cancelled, &error), "forged cleanup removed current proxy");
    write(receipt(record), "broken");
    require(!inspectVideoProxyCleanup(root, cancelled, &cleanupPlan, &error) && QFileInfo::exists(payload), "corrupt receipt granted deletion");
    write(receipt(record), oldManifest);
    write(payload, corrupt);
    require(inspectVideoProxyCleanup(root, cancelled, &cleanupPlan, &error) && cleanupPlan.entries.isEmpty(), "changed old payload considered owned");
    write(payload, payloadBytes);
    // 任意当前登记仍引用此副本时，即使原登记已替换也不应清理它。
    auto shared = record; shared.assetId = id(); const auto sharedManifest = QDir(root).filePath(shared.assetId + ".0.json");
    write(sharedManifest, QJsonDocument(videoProxyRecordJson(shared)).toJson(QJsonDocument::Compact));
    require(inspectVideoProxyCleanup(root, cancelled, &cleanupPlan, &error) && cleanupPlan.entries.isEmpty(), "secondary active reference ignored");
    require(QFile::remove(sharedManifest), "remove test-owned reference");
    require(inspectVideoProxyCleanup(root, cancelled, &cleanupPlan, &error), error);
    require(saveVideoProxy(root, third, generated, cancelled, &error), error);
    require(!cleanVideoProxies(cleanupPlan, cancelled, &cleanupResult, &error) && cleanupResult.removedFiles == 0
        && QFileInfo::exists(payload), "stale reviewed catalog cleaned after new generation");
    require(inspectVideoProxyCleanup(root, cancelled, &cleanupPlan, &error) && cleanupPlan.entries.size() == 2, error);
    require(cleanVideoProxies(cleanupPlan, cancelled, &cleanupResult, &error) && cleanupResult.removedFiles == 4
        && cleanupResult.removedBytes == record.proxy.fileSize * 2 && !QFileInfo::exists(payload)
        && !QFileInfo::exists(receipt(record)) && verifyStoredVideoProxy(root, third, cancelled, &error)
        && read(legacy) == payloadBytes && read(unknown) == "keep me", "cleanup removed wrong files or reported wrong totals");
    // 中断发生在副本移除后时，剩余归属回执可再次检查并清理。
    write(receipt(record), oldManifest);
    require(inspectVideoProxyCleanup(root, cancelled, &cleanupPlan, &error) && cleanupPlan.entries.size() == 1
        && cleanupPlan.bytes == 0 && cleanVideoProxies(cleanupPlan, cancelled, &cleanupResult, &error)
        && cleanupResult.removedFiles == 1 && cleanupResult.removedBytes == 0, "orphan receipt recovery failed");
    require(!inspectVideoProxyCleanup(foreign, cancelled, &cleanupPlan, &error) && read(QDir(foreign).filePath("keep.txt")) == "unrelated", "cleanup adopted unowned directory");
    const auto capacityRoot = fixture.filePath("capacity");
    require(saveVideoProxy(capacityRoot, record, generated, cancelled, &error), error);
    // 四个已有项加 4089 个文件，再加操作锁达到 4094；不能再开始需要三个新项的保存。
    for (int index = 0; index < 4089; ++index) write(QDir(capacityRoot).filePath(QString("retained-%1.bin").arg(index)), {});
    const auto capacityManifest = QDir(capacityRoot).filePath(record.assetId + ".0.json");
    require(!saveVideoProxy(capacityRoot, next, generated, cancelled, &error) && error.contains("4096")
        && read(capacityManifest) == oldManifest && !QFileInfo::exists(storedVideoProxyPath(capacityRoot, next)), "catalog new-entry budget exceeded");
    require(QFile::remove(QDir(capacityRoot).filePath("retained-4088.bin")), "remove test-owned capacity entry");
    require(saveVideoProxy(capacityRoot, next, generated, cancelled, &error), error);
    require(!saveVideoProxy(capacityRoot, third, generated, cancelled, &error), "capacity not enforced after replacement");
    require(inspectVideoProxyCleanup(capacityRoot, cancelled, &cleanupPlan, &error)
        && cleanVideoProxies(cleanupPlan, cancelled, &cleanupResult, &error) && cleanupResult.removedFiles == 2
        && saveVideoProxy(capacityRoot, third, generated, cancelled, &error), "cleanup did not recover capacity for next generation");
    require(read(original) == bytes, "catalog changed original");
    std::cout << "PASS proxy persistence, exact reconnect, receipt ownership, stale/corrupt/unknown cleanup protection and capacity recovery\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication application(argc, argv);
    try { const auto args = application.arguments(); require(args.size() == 2, "expected encoder"); store(args[1]); return 0; }
    catch (const std::exception& error) { std::cerr << "FAIL " << error.what() << '\n'; return 1; }
}
