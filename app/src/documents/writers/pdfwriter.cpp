#include "../exportdocument.h"

#include <QDir>
#include <QFileInfo>
#include <QFontDatabase>
#include <QPainter>
#include <QPdfWriter>
#include <QRawFont>
#include <QSaveFile>
#include <QSet>
#include <QTextLayout>

#include <memory>
#include <vector>

namespace sceneforge::documents {
namespace {
struct PlacedLine {
    QTextLine line;
    QPointF position;
    int page = 0;
};
bool heading(const QString& kind)
{
    return kind == QStringLiteral("episode") || kind == QStringLiteral("section")
        || kind == QStringLiteral("scene_heading");
}
}

bool writePdf(const ExportDocument& document, const QString& path, QString* error)
{
    if (QFileInfo::exists(path)) { *error = QStringLiteral("输出位置已有文件，不会覆盖。"); return false; }
#ifdef Q_OS_WIN
    // offscreen 不枚举系统字体；同时加载真实粗体，避免合成粗体重复 PDF 文本层。
    for (const auto& file : {"msyh.ttc", "msyhbd.ttc"}) {
        const auto fontPath = QDir(qEnvironmentVariable("WINDIR")).filePath(QStringLiteral("Fonts/") + QLatin1String(file));
        if (QFileInfo::exists(fontPath)) QFontDatabase::addApplicationFont(fontPath);
    }
#endif
    const auto families = QFontDatabase::families();
    QString family;
    for (const auto& preferred : {QStringLiteral("Microsoft YaHei"), QStringLiteral("Noto Sans CJK SC"), QStringLiteral("Arial")}) {
        if (families.contains(preferred)) { family = preferred; break; }
    }
    if (family.isEmpty()) { *error = QStringLiteral("没有可用的打印字体，无法生成 PDF。"); return false; }
    const auto rawFont = QRawFont::fromFont(QFont(family, 11));
    QSet<char32_t> characters;
    for (const auto& paragraph : document.paragraphs) {
        for (const auto character : paragraph.text.toUcs4()) characters.insert(character);
    }
    for (const auto character : document.title.toUcs4()) characters.insert(character);
    for (const auto character : characters) {
        if (character > 32 && !rawFont.supportsCharacter(static_cast<uint>(character))) {
            *error = QStringLiteral("当前 PDF 字体不支持字符 U+%1，请调整内容或选择 DOCX。")
                .arg(QString::number(static_cast<uint>(character), 16).toUpper());
            return false;
        }
    }
    QSaveFile output(path);
    if (!output.open(QIODevice::WriteOnly)) { *error = QStringLiteral("无法创建 PDF 输出文件。"); return false; }
    {
        QPdfWriter writer(&output);
        writer.setTitle(document.title);
        writer.setCreator(QStringLiteral("SceneForge"));
        writer.setAuthor(document.author);
        writer.setResolution(96);
        writer.setPageSize(QPageSize(QPageSize::A4));
        writer.setPageMargins(QMarginsF(20, 20, 20, 20), QPageLayout::Millimeter);
        const qreal pageHeight = writer.height() - 32;
        std::vector<std::unique_ptr<QTextLayout>> layouts;
        QList<PlacedLine> lines;
        qreal y = 0;
        int page = 0;
        for (const auto& paragraph : document.paragraphs) {
            if (paragraph.pageBreakBefore && y > 0) { ++page; y = 0; }
            const bool isHeading = heading(paragraph.kind);
            QFont font(family, paragraph.kind == QStringLiteral("title") ? 18 : isHeading ? 13 : 11);
            if (isHeading || paragraph.kind == QStringLiteral("title") || paragraph.kind == QStringLiteral("character")) font.setBold(true);
            if (paragraph.kind == QStringLiteral("parenthetical")) font.setItalic(true);
            qreal left = 0;
            qreal right = 0;
            if (document.templateId == QStringLiteral("screenplay")) {
                if (paragraph.kind == QStringLiteral("character")) { left = 160; right = 80; }
                if (paragraph.kind == QStringLiteral("dialogue") || paragraph.kind == QStringLiteral("parenthetical")) { left = 80; right = 80; }
            }
            auto text = paragraph.text;
            text.replace(QLatin1Char('\n'), QChar::LineSeparator);
            auto layout = std::make_unique<QTextLayout>(text.isEmpty() ? QStringLiteral(" ") : text, font, &writer);
            QTextOption option;
            option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
            if (paragraph.kind == QStringLiteral("transition")) option.setAlignment(Qt::AlignRight);
            layout->setTextOption(option);
            layout->beginLayout();
            bool firstLine = true;
            while (true) {
                auto line = layout->createLine();
                if (!line.isValid()) break;
                line.setLineWidth(writer.width() - left - right);
                line.setPosition(QPointF(0, 0));
                const auto reserve = firstLine && (isHeading || paragraph.kind == QStringLiteral("character")) ? 3 : 1;
                if (y > 0 && y + line.height() * reserve > pageHeight) { ++page; y = 0; }
                if (page >= 256) {
                    layout->endLayout();
                    *error = QStringLiteral("PDF 超过 256 页，请按剧集拆分导出。"); return false;
                }
                lines.append({line, QPointF(left, y), page});
                y += line.height();
                firstLine = false;
            }
            layout->endLayout();
            layouts.push_back(std::move(layout));
            y += document.templateId == QStringLiteral("plain") ? 6 : 11;
        }
        // 按实际行排版并只绘制当前页的行，避免裁剪整篇文档时隐藏文字重复进入相邻页文本层。
        QPainter painter(&writer);
        if (!painter.isActive()) { *error = QStringLiteral("无法开始 PDF 绘制。"); return false; }
        qsizetype index = 0;
        for (int current = 0; current <= page; ++current) {
            if (current > 0 && !writer.newPage()) { *error = QStringLiteral("PDF 分页失败。"); return false; }
            while (index < lines.size() && lines[index].page == current) {
                lines[index].line.draw(&painter, lines[index].position);
                ++index;
            }
            painter.setFont(QFont(family, 9));
            painter.setPen(Qt::black);
            painter.drawText(QRectF(0, pageHeight + 10, writer.width(), 22), Qt::AlignCenter,
                QStringLiteral("%1 · %2 / %3").arg(document.title.left(48)).arg(current + 1).arg(page + 1));
        }
        painter.end();
    }
    if (!output.commit()) { *error = QStringLiteral("PDF 保存失败。"); return false; }
    return true;
}

} // 命名空间 sceneforge::documents
