#include "stillimage.h"
#include "../project/visualasset.h"
#include <QBuffer>
#include <QColorSpace>
#include <QCryptographicHash>
#include <QFile>
#include <QImageReader>
#include <algorithm>

namespace sceneforge::media {
namespace {
bool fail(QString* error, const QString& message) { if (error) *error = message; return false; }
bool boundedSize(QSize size)
{ return size.width() > 0 && size.height() > 0 && qint64(size.width()) * size.height() <= project::maximumVisualImagePixels; }
// Qt 的 PNG 插件可能仅解码 APNG 的第一帧；静态图片入口不得静默丢弃动画。
bool animatedPng(const QByteArray& bytes)
{
    if (!bytes.startsWith(QByteArray::fromHex("89504e470d0a1a0a"))) return false;
    qsizetype cursor = 8;
    while (bytes.size() - cursor >= 12) {
        const auto* p = reinterpret_cast<const unsigned char*>(bytes.constData() + cursor);
        const quint32 length = (quint32(p[0]) << 24) | (quint32(p[1]) << 16) | (quint32(p[2]) << 8) | p[3];
        if (length > quint64(bytes.size() - cursor - 12)) return false;
        if (bytes.mid(cursor + 4, 4) == "acTL") return true;
        cursor += qsizetype(length) + 12;
    }
    return false;
}
}
bool decodeStillImage(const QString& path, const QString& sha256, bool allowUntaggedSRgb,
    QSize maximumDisplaySize, const std::atomic_bool& cancelled, StillImageFrame* output, QString* error)
{
    if (error) error->clear();
    const auto stopped = [&] { return cancelled.load() ? fail(error, QStringLiteral("静态图片解码已取消。")) : true; };
    if (!stopped()) return false;
    if (!output || (maximumDisplaySize != QSize{} && !boundedSize(maximumDisplaySize))
        || sha256.size() != 64 || !std::all_of(sha256.cbegin(), sha256.cend(), [](QChar c) {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        })) return fail(error, QStringLiteral("静态图片摘要、接收对象或显示尺寸无效。"));
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() <= 0 || file.size() > project::maximumVisualImageBytes)
        return fail(error, QStringLiteral("静态图片无法读取或超过 32 MiB。"));
    const auto bytes = file.read(project::maximumVisualImageBytes + 1);
    if (file.error() != QFileDevice::NoError || !file.atEnd() || bytes.size() > project::maximumVisualImageBytes
        || QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex()) != sha256)
        return fail(error, QStringLiteral("静态图片字节与已登记摘要不一致。"));
    file.close();
    if (!stopped()) return false;
    QBuffer buffer; buffer.setData(bytes); buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer); reader.setAutoTransform(true);
    const auto format = reader.format(); const auto size = reader.size();
    if ((format != "png" && format != "jpeg") || !boundedSize(size))
        return fail(error, QStringLiteral("静态图片仅支持可解码的 PNG/JPEG，最多 1600 万像素。"));
    if (reader.supportsAnimation() || reader.imageCount() > 1 || animatedPng(bytes))
        return fail(error, QStringLiteral("该文件包含动画或多帧内容，不能作为单张静态图片读取。"));
    StillImageFrame result; result.facts.encodedSize = size;
    result.facts.format = QString::fromLatin1(format); result.facts.orientation = int(reader.transformation());
    auto decoded = reader.read();
    if (decoded.isNull() || !boundedSize(decoded.size()))
        return fail(error, QStringLiteral("静态图片无法完整解码或实际尺寸超过上限：%1").arg(reader.errorString()));
    if (!stopped()) return false;
    result.facts.orientedSize = decoded.size(); result.facts.hasAlpha = decoded.hasAlphaChannel();
    result.facts.colorAssumed = !decoded.colorSpace().isValid();
    if (result.facts.colorAssumed) {
        if (!allowUntaggedSRgb) return fail(error, QStringLiteral("图片缺少有效色彩描述，请明确选择按 sRGB 解释后再预览。"));
        result.facts.sourceColor = QStringLiteral("未知（用户选择按 sRGB 解释）");
        decoded.setColorSpace(QColorSpace::SRgb);
    } else {
        result.facts.sourceColor = decoded.colorSpace().description();
        if (result.facts.sourceColor.isEmpty()) result.facts.sourceColor = QStringLiteral("内嵌有效色彩描述");
    }
    result.image = decoded.convertedToColorSpace(QColorSpace::SRgb, QImage::Format_RGBA64);
    if (result.image.isNull()) return fail(error, QStringLiteral("无法将图片色彩转换到 sRGB 预览画布。"));
    if (maximumDisplaySize != QSize{} && (result.image.width() > maximumDisplaySize.width() || result.image.height() > maximumDisplaySize.height()))
        result.image = result.image.scaled(maximumDisplaySize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    if (result.image.isNull()) return fail(error, QStringLiteral("无法缩放静态图片预览。"));
    if (!stopped()) return false;
    *output = std::move(result); return true;
}
} // 命名空间 sceneforge::media
