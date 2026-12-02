#include "fdxwriter.h"

#include <QFileInfo>
#include <QMap>
#include <QSaveFile>
#include <QXmlStreamWriter>

namespace sceneforge::documents {

FdxOutput formatFdx(const ExportDocument& document)
{
    FdxOutput result;
    static const QMap<QString, QString> types = {{"scene_heading", "Scene Heading"}, {"action", "Action"},
        {"character", "Character"}, {"dialogue", "Dialogue"}, {"parenthetical", "Parenthetical"}, {"transition", "Transition"}};
    static const QMap<QString, QString> labels = {{"episode", "剧集"}, {"section", "附录"}, {"meta", "版本信息"},
        {"title", "标题"}, {"note", "交付备注"}, {"unstructured_text", "自由文本"}, {"scene_description", "场景描述"},
        {"narration", "旁白"}, {"voice_over", "画外音"}, {"sound_effect", "音效"}, {"music", "音乐"}};
    QXmlStreamWriter xml(&result.bytes);
    xml.setAutoFormatting(true);
    xml.writeStartDocument();
    xml.writeStartElement(QStringLiteral("FinalDraft"));
    xml.writeAttribute(QStringLiteral("DocumentType"), QStringLiteral("Script"));
    xml.writeAttribute(QStringLiteral("Template"), QStringLiteral("No"));
    xml.writeAttribute(QStringLiteral("Version"), QStringLiteral("3"));
    const auto paragraph = [&](const QString& type, const QString& text) {
        xml.writeStartElement(QStringLiteral("Paragraph"));
        xml.writeAttribute(QStringLiteral("Type"), type);
        xml.writeTextElement(QStringLiteral("Text"), text);
        xml.writeEndElement();
    };
    xml.writeStartElement(QStringLiteral("TitlePage"));
    xml.writeStartElement(QStringLiteral("Content"));
    paragraph(QStringLiteral("Action"), document.title);
    result.preview = QStringLiteral("[标题页]\n") + document.title;
    if (!document.author.isEmpty()) {
        paragraph(QStringLiteral("Action"), document.author);
        result.preview += QLatin1Char('\n') + document.author;
    }
    xml.writeEndElement(); xml.writeEndElement();
    xml.writeStartElement(QStringLiteral("Content"));
    for (qsizetype i = 0; i < document.paragraphs.size(); ++i) {
        const auto& row = document.paragraphs[i];
        if (i == 0 && row.kind == QStringLiteral("title")) continue;
        auto type = types.value(row.kind);
        auto text = row.text;
        if (type.isEmpty()) {
            type = QStringLiteral("Action");
            text.prepend(labels.value(row.kind, row.kind) + QStringLiteral("："));
            result.warnings.append(QStringLiteral("第 %1 段：%2 转为带说明的动作段落，原类型/分集关系不能无损交换。")
                .arg(i + 1).arg(labels.value(row.kind, row.kind)));
        }
        paragraph(type, text);
        result.preview += QStringLiteral("\n\n[%1]\n%2").arg(type, text);
    }
    xml.writeEndElement(); xml.writeEndElement(); xml.writeEndDocument();
    if (xml.hasError() || result.bytes.size() > 8 * 1024 * 1024) {
        result.bytes.clear(); result.preview.clear();
        result.error = QStringLiteral("FDX 内容无法编码或超过 8 MiB，请调整内容或按集导出。");
    }
    return result;
}

bool writeFdx(const ExportDocument& document, const QString& path, QString* error)
{
    const auto output = formatFdx(document);
    if (!output.error.isEmpty()) { *error = output.error; return false; }
    if (QFileInfo::exists(path)) { *error = QStringLiteral("输出位置已有文件，不会覆盖。"); return false; }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(output.bytes) != output.bytes.size() || !file.commit()) {
        *error = QStringLiteral("无法保存 FDX 文件。"); return false;
    }
    return true;
}

} // 命名空间 sceneforge::documents
