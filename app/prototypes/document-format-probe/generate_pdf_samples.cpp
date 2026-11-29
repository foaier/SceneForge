#include <QFont>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QPageLayout>
#include <QPageSize>
#include <QPdfWriter>
#include <QCoreApplication>
#include <QVector>

#include <iostream>

namespace {

bool writeQtPaintedTextPdf(const QString& path)
{
    QPdfWriter writer(path);
    writer.setTitle(QStringLiteral("镜造 PDF 文本绘制样例"));
    writer.setCreator(QStringLiteral("SceneForge document-format probe"));
    writer.setPageSize(QPageSize(QPageSize::A4));
    writer.setPageMargins(QMarginsF(18, 18, 18, 18), QPageLayout::Millimeter);

    QPainter painter(&writer);
    if (!painter.isActive()) {
        return false;
    }

    painter.setPen(Qt::black);
    painter.setFont(QFont(QStringLiteral("Arial"), 18, QFont::Bold));
    painter.drawText(90, 110, QStringLiteral("INT. OLD THEATRE - NIGHT"));

    painter.setFont(QFont(QStringLiteral("Arial"), 11));
    painter.drawText(90, 170, QStringLiteral("Dust floats through a narrow beam of light."));
    painter.drawText(300, 250, QStringLiteral("MAYA"));
    painter.drawText(250, 285, QStringLiteral("The last reel is still here."));
    painter.drawText(90, 350, QStringLiteral("A projector clicks behind the curtain."));

    // 第二列故意放置不同内容，供检查器验证阅读顺序和段落归属。
    painter.drawText(340, 455, QStringLiteral("INT. PROJECTION ROOM - CONTINUOUS"));
    painter.drawText(340, 510, QStringLiteral("LEO"));
    painter.drawText(300, 545, QStringLiteral("Then we watch it together."));
    painter.end();
    return true;
}

bool writeTextLayerPdf(const QString& path)
{
    const QByteArray content = QByteArrayLiteral(
        "BT /F1 16 Tf 54 780 Td (INT. OLD THEATRE - NIGHT) Tj ET\n"
        "BT /F1 12 Tf 54 746 Td (Dust floats through a narrow beam of light.) Tj ET\n"
        "BT /F1 12 Tf 180 704 Td (MAYA) Tj ET\n"
        "BT /F1 12 Tf 144 686 Td (The last reel is still here.) Tj ET\n"
        "BT /F1 12 Tf 54 656 Td (A projector clicks behind the curtain.) Tj ET\n"
        "BT /F1 12 Tf 340 780 Td (INT. PROJECTION ROOM - CONTINUOUS) Tj ET\n"
        "BT /F1 12 Tf 430 738 Td (LEO) Tj ET\n"
        "BT /F1 12 Tf 380 720 Td (Then we watch it together.) Tj ET\n");

    QByteArray pdf = QByteArrayLiteral("%PDF-1.4\n");
    QVector<qint64> objectOffsets(6, 0);
    const auto appendObject = [&pdf, &objectOffsets](int number, const QByteArray& body) {
        objectOffsets[number] = pdf.size();
        pdf += QByteArray::number(number) + QByteArrayLiteral(" 0 obj\n") + body
            + QByteArrayLiteral("\nendobj\n");
    };

    appendObject(1, QByteArrayLiteral("<< /Type /Catalog /Pages 2 0 R >>"));
    appendObject(2, QByteArrayLiteral("<< /Type /Pages /Kids [3 0 R] /Count 1 >>"));
    appendObject(3, QByteArrayLiteral(
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 595 842] "
        "/Resources << /Font << /F1 4 0 R >> >> /Contents 5 0 R >>"));
    appendObject(4, QByteArrayLiteral(
        "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding /WinAnsiEncoding >>"));
    appendObject(5, QByteArrayLiteral("<< /Length ") + QByteArray::number(content.size())
        + QByteArrayLiteral(" >>\nstream\n") + content + QByteArrayLiteral("endstream"));

    const qint64 xrefOffset = pdf.size();
    pdf += QByteArrayLiteral("xref\n0 6\n0000000000 65535 f \n");
    for (int number = 1; number <= 5; ++number) {
        pdf += QByteArray::number(objectOffsets.at(number)).rightJustified(10, '0')
            + QByteArrayLiteral(" 00000 n \n");
    }
    pdf += QByteArrayLiteral("trailer\n<< /Size 6 /Root 1 0 R >>\nstartxref\n")
        + QByteArray::number(xrefOffset) + QByteArrayLiteral("\n%%EOF\n");

    QFile output(path);
    if (!output.open(QIODevice::WriteOnly)) {
        return false;
    }
    return output.write(pdf) == pdf.size();
}

bool writeScannedImagePdf(const QString& path)
{
    QImage page(1240, 1754, QImage::Format_Grayscale8);
    page.fill(245);

    QPainter scan(&page);
    scan.setPen(QColor(35, 35, 35));
    scan.setFont(QFont(QStringLiteral("Arial"), 38, QFont::Bold));
    scan.drawText(110, 180, QStringLiteral("INT. ARCHIVE - DAY"));
    scan.setFont(QFont(QStringLiteral("Arial"), 29));
    scan.drawText(110, 300, QStringLiteral("The label is almost unreadable."));
    scan.drawText(390, 455, QStringLiteral("MAYA"));
    scan.drawText(310, 510, QStringLiteral("We have the wrong box."));
    scan.drawText(110, 650, QStringLiteral("A handwritten note is visible below."));
    scan.drawText(110, 900, QStringLiteral("[IMAGE-ONLY PAGE: NO TEXT LAYER]"));
    scan.end();

    QPdfWriter writer(path);
    writer.setTitle(QStringLiteral("镜造 PDF 扫描图样例"));
    writer.setCreator(QStringLiteral("SceneForge document-format probe"));
    writer.setPageSize(QPageSize(QPageSize::A4));
    writer.setPageMargins(QMarginsF(0, 0, 0, 0), QPageLayout::Millimeter);

    QPainter painter(&writer);
    if (!painter.isActive()) {
        return false;
    }
    painter.drawImage(writer.pageLayout().paintRectPixels(writer.resolution()), page);
    painter.end();
    return true;
}

} // namespace

int main(int argc, char* argv[])
{
    QGuiApplication application(argc, argv);
    const QStringList arguments = QCoreApplication::arguments();
    if (arguments.size() != 2) {
        std::cerr << "用法: SceneForgePdfSampleGenerator <输出目录>\n";
        return 2;
    }

    const QString directory = QDir::cleanPath(arguments.at(1));
    if (!QDir().mkpath(directory)) {
        std::cerr << "无法创建输出目录。\n";
        return 1;
    }

    const bool drawnTextWritten = writeQtPaintedTextPdf(directory + QStringLiteral("/text-drawn.pdf"));
    const bool textLayerWritten = writeTextLayerPdf(directory + QStringLiteral("/text-layer.pdf"));
    const bool scanWritten = writeScannedImagePdf(directory + QStringLiteral("/scan-image-only.pdf"));
    if (!drawnTextWritten || !textLayerWritten || !scanWritten) {
        std::cerr << "PDF 样例生成失败。\n";
        return 1;
    }

    std::cout << "已生成文本绘制 PDF、含文本层 PDF 和纯图像 PDF 样例。\n";
    return 0;
}
