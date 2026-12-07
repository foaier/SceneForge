#include "probechecks.h"
#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <array>
#include <iostream>

namespace sceneforge::probe {
namespace {
int sample16(const unsigned char *bytes, int offset)
{
    return bytes[offset] | (int(bytes[offset + 1]) << 8);
}

QByteArray fileDigest(const QString &path)
{
    QFile input(path);
    require(input.open(QIODevice::ReadOnly), "color source cannot be read");
    QCryptographicHash digest(QCryptographicHash::Sha256);
    require(digest.addData(&input), "color source digest failed");
    return digest.result().toHex();
}
} // 匿名命名空间

void checkColorOverride()
{
    constexpr std::array levels{64, 128, 256, 384, 512, 640, 768, 940};
    const QString name = QStringLiteral("color-tagged-unknown-10bit.mkv");
    const QString path = QStringLiteral("fixtures/") + name;
    QFile manifest(QStringLiteral("fixtures/color-manifest.json"));
    require(manifest.open(QIODevice::ReadOnly), "independent color metadata record missing");
    const auto original = QJsonDocument::fromJson(manifest.readAll()).object().value(name).toObject();
    const auto digest = fileDigest(path);
    require(!original.isEmpty() && digest == original.value(QStringLiteral("sha256")).toString().toUtf8(),
            "unknown-color source is not the independently probed fixture");
    const auto probed = original.value(QStringLiteral("probed")).toObject();
    for (const auto &group : {QStringLiteral("streams"), QStringLiteral("frames")}) {
        const auto rows = probed.value(group).toArray();
        require(rows.size() == 1, "unknown-color fixture metadata incomplete");
        const auto row = rows.at(0).toObject();
        require(!row.contains(QStringLiteral("color_space")) && !row.contains(QStringLiteral("color_transfer"))
                    && row.value(QStringLiteral("color_range")) == QStringLiteral("tv"),
                "fixture must actually have unknown matrix/transfer and known limited range");
    }

    auto settings = profile();
    Mlt::Producer source(settings, "loader", path.toUtf8().constData());
    require(source.is_valid() && source.get_length() == 1, "unknown-color override source missing");
    source.set("audio_index", -1);
    // 这里只验证显式选定的解释；不得根据引擎推断替换独立探测的原始未知信息。
    // 不指定传递特性，确认矩阵覆盖不会同时伪造来源的 SDR/HDR 声明。
    source.set("force_colorspace", 709);
    source.set("force_full_range", 0);
    auto raw = frameAt(source, 0);
    auto format = mlt_image_yuv420p10;
    int width = 640;
    int height = 360;
    const auto *pixels = raw->get_image(format, width, height);
    require(pixels && format == mlt_image_yuv420p10 && width == 640 && height == 360,
            "explicit color interpretation changed the requested format");
    for (int bar = 0; bar < 8; ++bar) {
        const int x = bar * 80 + 40;
        require(sample16(pixels, (180 * width + x) * 2) == levels[bar]
                    && sample16(pixels, width * height * 2 + (90 * (width / 2) + x / 2) * 2) == 512
                    && sample16(pixels, width * height * 5 / 2 + (90 * (width / 2) + x / 2) * 2) == 512,
                "explicit matrix interpretation changed unknown source codes at bar=" + std::to_string(bar));
    }
    require(raw->get_int("colorspace") == 709 && raw->get_int("color_trc") == 2,
            "explicit matrix interpretation fabricated a transfer characteristic");
    require(fileDigest(path) == digest, "color interpretation modified the source file");
    std::cout << "PASS explicit Rec709 matrix/limited-range interpretation: exact 10-bit codes; "
                 "original matrix/transfer still unknown; no display/HDR claim\n";
}

} // 命名空间 sceneforge::probe
