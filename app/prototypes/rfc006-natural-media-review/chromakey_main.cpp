#include "chromakeyframe.h"
#include <QColor>
#include <QColorSpace>
#include <QFile>
#include <QCoreApplication>
#include <QImageReader>
#include <QPainter>
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace sceneforge::media;

namespace {
QImage readImage(const QString& path, QImage::Format format)
{
    QImageReader reader(path);
    reader.setAutoTransform(false);
    auto image = reader.read();
    if (image.isNull()) throw std::runtime_error(reader.errorString().toStdString());
    if (image.format() != format) image = image.convertToFormat(format);
    if (image.isNull()) throw std::runtime_error("image format conversion failed");
    return image;
}

QRgba64 pixel(const QImage& image, int x, int y)
{
    return reinterpret_cast<const QRgba64*>(image.constScanLine(y))[x];
}

void run(const QStringList& args)
{
    if (args.size() != 10 && args.size() != 13)
        throw std::runtime_error("usage: tool source.png reference-alpha.png keyed.png composite.png similarity softness edge feather spill [key-r key-g key-b]");
    auto source = readImage(args[1], QImage::Format_RGBA64);
    auto reference = readImage(args[2], QImage::Format_RGBA64);
    if (source.size() != reference.size()) throw std::runtime_error("source/reference sizes differ");
    if (source.colorSpace().isValid() && source.colorSpace() != QColorSpace(QColorSpace::SRgb))
        source = source.convertedToColorSpace(QColorSpace(QColorSpace::SRgb));

    constexpr int sampleLeft = 1120, sampleTop = 260, sampleRight = 1340, sampleBottom = 520;
    std::array<std::vector<quint16>, 3> samples;
    for (auto& channel : samples) channel.reserve(size_t(sampleRight - sampleLeft) * (sampleBottom - sampleTop));
    const auto rawPath = args[1].left(args[1].lastIndexOf('.')) + ".rgba64";
    QFile raw(rawPath);
    if (!raw.open(QIODevice::ReadOnly) || raw.size() != qint64(source.width()) * source.height() * 8)
        throw std::runtime_error("decoded RGBA64 sampling file beside source PNG is missing or has an unexpected length");
    const auto rawPixel = [&](int x, int y) {
        if (!raw.seek((qint64(y) * source.width() + x) * 8)) throw std::runtime_error("cannot seek the key sample");
        const auto bytes = raw.read(8);
        if (bytes.size() != 8) throw std::runtime_error("cannot read the key sample");
        const auto word = [&](int offset) { return quint16(quint8(bytes[offset]) | (quint16(quint8(bytes[offset + 1])) << 8)); };
        return QRgba64::fromRgba64(word(0), word(2), word(4), word(6));
    };
    for (int y = sampleTop; y < sampleBottom; ++y) {
        for (int x = sampleLeft; x < sampleRight; ++x) {
            const auto sample = rawPixel(x, y);
            samples[0].push_back(sample.red());
            samples[1].push_back(sample.green());
            samples[2].push_back(sample.blue());
        }
    }
    std::array<double, 3> keyColor{};
    std::array<double, 3> keyColorDecoded{};
    for (size_t channel = 0; channel < samples.size(); ++channel) {
        auto& values = samples[channel];
        auto middle = values.begin() + static_cast<std::ptrdiff_t>(values.size() / 2);
        std::nth_element(values.begin(), middle, values.end());
        const double encoded = *middle / 65535.;
        keyColorDecoded[channel] = encoded;
        keyColor[channel] = encoded;
    }
    ChromaKeySettings settings;
    settings.color = keyColor;
    bool ok = false;
    settings.similarity = args[5].toDouble(&ok); if (!ok) throw std::runtime_error("invalid similarity");
    settings.softness = args[6].toDouble(&ok); if (!ok) throw std::runtime_error("invalid softness");
    settings.edgeRadius = args[7].toInt(&ok); if (!ok) throw std::runtime_error("invalid edge radius");
    settings.featherRadius = args[8].toInt(&ok); if (!ok) throw std::runtime_error("invalid feather radius");
    settings.spill = args[9].toDouble(&ok); if (!ok) throw std::runtime_error("invalid spill");
    if (args.size() == 13) {
        for (int channel = 0; channel < 3; ++channel) {
            settings.color[size_t(channel)] = args[10 + channel].toDouble(&ok);
            if (!ok) throw std::runtime_error("invalid key color");
        }
    }

    int roiLeft = source.width(), roiTop = source.height(), roiRight = -1, roiBottom = -1;
    for (int y = 0; y < reference.height(); ++y) {
        for (int x = 0; x < reference.width(); ++x) {
            if (pixel(reference, x, y).alpha() <= 512) continue;
            roiLeft = std::min(roiLeft, x);
            roiTop = std::min(roiTop, y);
            roiRight = std::max(roiRight, x);
            roiBottom = std::max(roiBottom, y);
        }
    }
    constexpr int roiPadding = 24;
    roiLeft = std::max(0, roiLeft - roiPadding);
    roiTop = std::max(0, roiTop - roiPadding);
    roiRight = std::min(source.width() - 1, roiRight + roiPadding);
    roiBottom = std::min(source.height() - 1, roiBottom + roiPadding);

    QImage keyed;
    QString error;
    if (!keyDisplayFrame(source, settings, &keyed, &error)) throw std::runtime_error(error.toStdString());

    quint64 intersection = 0, unionCount = 0, falsePositive = 0, falseNegative = 0;
    long double absoluteAlphaError = 0, edgeAlphaError = 0;
    quint64 edgePixelCount = 0, greenPixels = 0, transparentGreenPixels = 0;
    quint64 roiIntersection = 0, roiUnion = 0, roiFalsePositive = 0, roiFalseNegative = 0;
    long double roiAlphaError = 0, roiEdgeAlphaError = 0;
    quint64 roiEdgePixelCount = 0, roiPixels = 0;
    long double sourceEdgeGreenExcess = 0, keyedEdgeGreenExcess = 0;
    quint64 edgeGreenPixels = 0;
    for (int y = 0; y < source.height(); ++y) {
        for (int x = 0; x < source.width(); ++x) {
            const auto alpha = pixel(keyed, x, y).alpha();
            const auto expected = pixel(reference, x, y).alpha();
            const bool predictedForeground = alpha >= 32768;
            const bool expectedForeground = expected >= 32768;
            if (predictedForeground && expectedForeground) ++intersection;
            if (predictedForeground || expectedForeground) ++unionCount;
            if (predictedForeground && !expectedForeground) ++falsePositive;
            if (!predictedForeground && expectedForeground) ++falseNegative;
            absoluteAlphaError += std::abs(int(alpha) - int(expected)) / 65535.0L;
            if (expected > 512 && expected < 65023) {
                edgeAlphaError += std::abs(int(alpha) - int(expected)) / 65535.0L;
                ++edgePixelCount;
                const auto originalRgb = pixel(source, x, y);
                const auto keyedRgb = pixel(keyed, x, y);
                sourceEdgeGreenExcess += std::max(0, int(originalRgb.green()) - std::max(int(originalRgb.red()), int(originalRgb.blue()))) / 65535.0L;
                keyedEdgeGreenExcess += std::max(0, int(keyedRgb.green()) - std::max(int(keyedRgb.red()), int(keyedRgb.blue()))) / 65535.0L;
                ++edgeGreenPixels;
            }
            if (x >= roiLeft && x <= roiRight && y >= roiTop && y <= roiBottom) {
                ++roiPixels;
                if (predictedForeground && expectedForeground) ++roiIntersection;
                if (predictedForeground || expectedForeground) ++roiUnion;
                if (predictedForeground && !expectedForeground) ++roiFalsePositive;
                if (!predictedForeground && expectedForeground) ++roiFalseNegative;
                roiAlphaError += std::abs(int(alpha) - int(expected)) / 65535.0L;
                if (expected > 512 && expected < 65023) {
                    roiEdgeAlphaError += std::abs(int(alpha) - int(expected)) / 65535.0L;
                    ++roiEdgePixelCount;
                }
            }
            const auto rgb = pixel(source, x, y);
            if (rgb.green() > rgb.red() * 1.2 && rgb.green() > rgb.blue() * 1.2) {
                ++greenPixels;
                if (alpha < 32768) ++transparentGreenPixels;
            }
        }
    }

    QImage composite(source.size(), QImage::Format_RGBA64);
    composite.fill(QColor::fromRgba64(QRgba64::fromRgba64(8192, 32768, 65535, 65535)));
    QPainter painter(&composite);
    painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
    painter.drawImage(0, 0, keyed);
    painter.end();
    if (!keyed.save(args[3]) || !composite.save(args[4])) throw std::runtime_error("failed to save preview images");

    const long double pixels = static_cast<long double>(source.width()) * source.height();
    std::cout << "size=" << source.width() << 'x' << source.height()
        << " sample_region=" << sampleLeft << ',' << sampleTop << ',' << sampleRight - sampleLeft << ',' << sampleBottom - sampleTop
        << " sample_region_decoded_median=" << keyColorDecoded[0] << ',' << keyColorDecoded[1] << ',' << keyColorDecoded[2]
        << " key_color=" << settings.color[0] << ',' << settings.color[1] << ',' << settings.color[2]
        << " settings=" << settings.similarity << ',' << settings.softness << ',' << settings.edgeRadius << ','
        << settings.featherRadius << ',' << settings.spill
        << " similarity=" << settings.similarity << " softness=" << settings.softness
        << " edge=" << settings.edgeRadius << " feather=" << settings.featherRadius
        << " spill=" << settings.spill
        << " iou=" << (unionCount ? double(intersection) / double(unionCount) : 1.)
        << " false_positive=" << double(falsePositive) / double(pixels)
        << " false_negative=" << double(falseNegative) / double(pixels)
        << " alpha_mae=" << double(absoluteAlphaError / pixels)
        << " soft_edge_alpha_mae=" << (edgePixelCount ? double(edgeAlphaError / edgePixelCount) : 0.)
        << " soft_edge_pixels=" << edgePixelCount
        << " person_roi=" << roiLeft << ',' << roiTop << ',' << roiRight - roiLeft + 1 << ',' << roiBottom - roiTop + 1
        << " person_roi_iou=" << (roiUnion ? double(roiIntersection) / double(roiUnion) : 1.)
        << " person_roi_false_positive=" << double(roiFalsePositive) / double(roiPixels)
        << " person_roi_false_negative=" << double(roiFalseNegative) / double(roiPixels)
        << " person_roi_alpha_mae=" << double(roiAlphaError / roiPixels)
        << " person_roi_soft_edge_alpha_mae=" << (roiEdgePixelCount ? double(roiEdgeAlphaError / roiEdgePixelCount) : 0.)
        << " matte_edge_green_excess_in=" << (edgeGreenPixels ? double(sourceEdgeGreenExcess / edgeGreenPixels) : 0.)
        << " matte_edge_green_excess_out=" << (edgeGreenPixels ? double(keyedEdgeGreenExcess / edgeGreenPixels) : 0.)
        << " green_opaque_fraction=" << (greenPixels ? double(greenPixels - transparentGreenPixels) / double(greenPixels) : 0.)
        << "\n";
}
}

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    try {
        run(app.arguments());
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
