#include "../src/media/stillimage.h"
#include "../src/media/verifiedvisualsnapshot.h"
#include "../src/project/visualasset.h"
#include <QBuffer>
#include <QColorSpace>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <cmath>
#include <iostream>
#include <source_location>
#include <stdexcept>

using namespace sceneforge;
namespace {
void require(bool ok, const QString& message, std::source_location at = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(at.line()) + ": " + message).toStdString()); }
QString digest(const QByteArray& data)
{ return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex()); }
void write(const QString& path, const QByteArray& data)
{ QFile file(path); require(file.open(QIODevice::WriteOnly) && file.write(data) == data.size(), file.errorString()); }
QByteArray read(const QString& path)
{ QFile file(path); require(file.open(QIODevice::ReadOnly), file.errorString()); return file.readAll(); }
QByteArray encoded(QImage image, const char* format = "PNG")
{ QByteArray data; QBuffer buffer(&data); require(buffer.open(QIODevice::WriteOnly) && image.save(&buffer, format, 100), "fixture encoding failed"); return data; }
QByteArray u32(quint32 value)
{ QByteArray data(4, '\0'); for (int i = 0; i < 4; ++i) data[i] = char(value >> (24 - i * 8)); return data; }
QByteArray chunk(const QByteArray& type, const QByteArray& payload)
{
    const auto data = type + payload; quint32 crc = 0xffffffffU;
    for (const auto c : data) { crc ^= static_cast<unsigned char>(c); for (int bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ (0xedb88320U & (0U - (crc & 1))); }
    return u32(quint32(payload.size())) + data + u32(~crc);
}
void transparencyAndColor()
{
    QTemporaryDir dir; QString error; std::atomic_bool cancelled{false}; media::StillImageFrame output;
    const auto path = dir.filePath("transparent.png");
    QImage image(40, 20, QImage::Format_RGBA64); image.fill(QColor(32, 80, 120, 77));
    const auto bytes = encoded(image); write(path, bytes);
    require(!media::decodeStillImage(path, digest(bytes), false, {}, cancelled, &output, &error)
        && error.contains("sRGB") && output.image.isNull(), "untagged image silently interpreted");
    require(media::decodeStillImage(path, digest(bytes), true, QSize(10, 10), cancelled, &output, &error), error);
    require(output.facts.encodedSize == QSize(40, 20) && output.facts.orientedSize == QSize(40, 20)
        && output.facts.colorAssumed && output.facts.hasAlpha && output.image.size() == QSize(10, 5)
        && output.image.format() == QImage::Format_RGBA64 && output.image.colorSpace() == QColorSpace(QColorSpace::SRgb), "geometry/format/color facts lost");
    const auto pixel = output.image.pixelColor(4, 2);
    require(std::abs(pixel.red() - 32) <= 1 && std::abs(pixel.green() - 80) <= 1
        && std::abs(pixel.blue() - 120) <= 1 && pixel.alpha() == 77, "alpha or color changed by resize");
    require(media::decodeStillImage(path, digest(bytes), true, QSize(400, 400), cancelled, &output, &error)
        && output.image.size() == QSize(40, 20), "decoder enlarged original");
    image.fill(QColor(64, 64, 64, 77)); image.setColorSpace(QColorSpace::SRgbLinear);
    const auto linear = encoded(image); write(path, linear);
    require(media::decodeStillImage(path, digest(linear), false, {}, cancelled, &output, &error), error);
    const auto actual = output.image.pixelColor(8, 8);
    // 线性 64/255 经 sRGB 编码约为 137；验证实际像素转换而非仅写一个标签。
    require(!output.facts.colorAssumed && std::abs(actual.red() - 137) <= 2
        && std::abs(actual.green() - 137) <= 2 && actual.alpha() == 77, "embedded linear profile not applied");
    std::cout << "PASS PNG alpha, explicit unknown-color policy, actual linear-to-sRGB conversion and aspect fit\n";
}
void jpegOrientation()
{
    QTemporaryDir dir; QString error; std::atomic_bool cancelled{false}; media::StillImageFrame output;
    QImage image(40, 20, QImage::Format_RGB32);
    for (int y = 0; y < image.height(); ++y) for (int x = 0; x < image.width(); ++x) image.setPixelColor(x, y, x < 20 ? Qt::red : Qt::blue);
    auto data = encoded(image, "JPEG");
    require(data.startsWith(QByteArray::fromHex("ffd8")), "JPEG fixture signature");
    // 构造标准 EXIF Orientation=6，而不是预先旋转像素来假装读取方向成功。
    const auto exif = QByteArray::fromHex("45786966000049492a0008000000010012010300010000000600000000000000");
    QByteArray marker = QByteArray::fromHex("ffe1"); marker += char((exif.size() + 2) >> 8); marker += char(exif.size() + 2); marker += exif;
    data.insert(2, marker); const auto path = dir.filePath("rotated.jpg"); write(path, data);
    require(media::decodeStillImage(path, digest(data), true, {}, cancelled, &output, &error), error);
    require(output.facts.format == "jpeg" && output.facts.encodedSize == QSize(40, 20)
        && output.facts.orientedSize == QSize(20, 40) && output.facts.orientation != 0
        && output.image.size() == QSize(20, 40), "EXIF orientation lost");
    require(output.image.pixelColor(10, 5).red() > 240 && output.image.pixelColor(10, 35).blue() > 240, "EXIF rotated wrong direction");
    require(read(path) == data, "decoder rewrote original");
    std::cout << "PASS actual JPEG decoding and EXIF rotation with original preservation\n";
}
void rejectionAndAtomicOutput()
{
    QTemporaryDir dir; QString error; std::atomic_bool cancelled{false};
    QImage image(40, 20, QImage::Format_RGB32); image.fill(Qt::red);
    const auto original = encoded(image); const auto path = dir.filePath("input.png");
    media::StillImageFrame output; output.image = image; output.facts.sourceColor = "sentinel";
    const auto reject = [&](const QByteArray& data, const QString& hash, QSize size = {}) {
        write(path, data); error.clear();
        require(!media::decodeStillImage(path, hash, true, size, cancelled, &output, &error)
            && !error.isEmpty() && output.image == image && output.facts.sourceColor == "sentinel", "invalid decode published a partial frame");
    };
    reject(original, QString(64, '0'));
    reject(original, digest(original).toUpper());
    reject(original, digest(original), QSize(0, 10));
    reject(original, digest(original), QSize(16000001, 1));
    const auto broken = original.left(42); reject(broken, digest(broken));
    const auto arbitrary = QByteArray("this is not an image"); reject(arbitrary, digest(arbitrary));
    const auto bitmap = encoded(image, "BMP"); reject(bitmap, digest(bitmap));
    auto huge = original; auto header = original.mid(16, 13); header.replace(0, 8, u32(16000001) + u32(1));
    huge.replace(8, 25, chunk("IHDR", header)); reject(huge, digest(huge));
    auto animated = original; animated.insert(33, chunk("acTL", u32(2) + u32(0))); reject(animated, digest(animated));
    cancelled.store(true); reject(original, digest(original)); cancelled.store(false);
    QFile oversize(path); require(oversize.open(QIODevice::WriteOnly) && oversize.resize(project::maximumVisualImageBytes + 1), "oversize fixture"); oversize.close();
    require(!media::decodeStillImage(path, digest(original), true, {}, cancelled, &output, &error)
        && output.image == image, "oversize file accepted");
    std::cout << "PASS digest, pixel/file budget, malformed/multiframe format, cancellation and transactional output rejection\n";
}
void snapshots()
{
    QTemporaryDir root; QString error; std::atomic_bool cancelled{false};
    QImage image(40, 20, QImage::Format_RGBA64); image.fill(QColor(20, 30, 40, 80));
    image.setColorSpace(QColorSpace::SRgb); const auto bytes = encoded(image);
    QVariantMap asset{{"status", "accepted"}, {"rightsStatus", "owned"}, {"source", "test fixture"},
        {"createdAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}};
    require(project::storeVisualImageBytes(root.path(), bytes, &asset, &error), error);
    require(!asset.contains("fileSize"), "fixture must cover legacy image records without size");
    const auto original = QDir(root.path()).filePath(asset["path"].toString()); QString privatePath;
    {
        media::VerifiedVisualSnapshot snapshot;
        require(!snapshot.verifyOriginal(cancelled, &error) && snapshot.path().isEmpty(), "unprepared snapshot valid");
        require(!snapshot.prepare(root.path(), asset, bytes.size() - 1, cancelled, &error)
            && snapshot.path().isEmpty() && snapshot.fileSize() == 0, "per-task budget ignored");
        cancelled.store(true);
        require(!snapshot.prepare(root.path(), asset, project::maximumVisualImageBytes, cancelled, &error), "cancelled snapshot accepted");
        cancelled.store(false);
        require(snapshot.prepare(root.path(), asset, project::maximumVisualImageBytes, cancelled, &error), error);
        privatePath = snapshot.path();
        require(snapshot.fileSize() == bytes.size() && privatePath != original && read(privatePath) == bytes
            && platform::isMediaTemporaryFile(privatePath, "media-check") && snapshot.verifyOriginal(cancelled, &error), error);
        require(!snapshot.prepare(root.path(), asset, project::maximumVisualImageBytes, cancelled, &error)
            && snapshot.path() == privatePath, "prepared snapshot replaced");
        auto tampered = bytes; tampered[tampered.size() / 2] = char(tampered[tampered.size() / 2] ^ 1); write(original, tampered);
        require(!snapshot.verifyOriginal(cancelled, &error) && read(privatePath) == bytes, "same-length source replacement hidden");
        media::StillImageFrame frame;
        require(media::decodeStillImage(privatePath, asset["sha256"].toString(), false, {}, cancelled, &frame, &error), error);
        require(frame.image.pixelColor(10, 10).alpha() == 80, "sealed source not decodable");
        write(privatePath, tampered);
        require(!media::decodeStillImage(privatePath, asset["sha256"].toString(), false, {}, cancelled, &frame, &error), "task copy tamper hidden");
        write(original, bytes);
        require(snapshot.verifyOriginal(cancelled, &error), error);
        require(QFile::remove(original) && !snapshot.verifyOriginal(cancelled, &error), "missing original hidden");
        write(original, bytes);
    }
    require(!QFile::exists(privatePath) && read(original) == bytes, "snapshot cleanup deleted original or leaked task file");
    auto changed = asset; changed["sha256"] = QString(64, '0');
    media::VerifiedVisualSnapshot failed;
    require(!failed.prepare(root.path(), changed, project::maximumVisualImageBytes, cancelled, &error) && failed.path().isEmpty(), "mismatched source registered");
    require(failed.prepare(root.path(), asset, project::maximumVisualImageBytes, cancelled, &error), "failed attempt left unusable task copy");
    changed = asset; changed["path"] = "../outside.png";
    media::VerifiedVisualSnapshot unsafe;
    require(!unsafe.prepare(root.path(), changed, project::maximumVisualImageBytes, cancelled, &error), "unsafe path accepted");
    std::cout << "PASS immutable visual snapshots, legacy metadata, source/copy tamper, cancellation, cleanup and safe retries\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    try { transparencyAndColor(); jpegOrientation(); rejectionAndAtomicOutput(); snapshots(); return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
