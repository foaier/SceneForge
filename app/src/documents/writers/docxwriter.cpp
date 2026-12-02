#include "../exportdocument.h"

#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QXmlStreamWriter>
#include <zip.h>

#include <functional>

namespace sceneforge::documents {
namespace {
const QString wordNamespace = QStringLiteral("http://schemas.openxmlformats.org/wordprocessingml/2006/main");
const QString relationshipNamespace = QStringLiteral("http://schemas.openxmlformats.org/officeDocument/2006/relationships");
QByteArray xml(const std::function<void(QXmlStreamWriter&)>& write)
{
    QByteArray bytes;
    QXmlStreamWriter writer(&bytes);
    writer.writeStartDocument();
    write(writer);
    writer.writeEndDocument();
    return bytes;
}
void valueElement(QXmlStreamWriter& writer, const QString& name, const QString& value)
{
    writer.writeEmptyElement(QStringLiteral("w:") + name);
    writer.writeAttribute(QStringLiteral("w:val"), value);
}
void textRun(QXmlStreamWriter& writer, const QString& text)
{
    writer.writeStartElement(QStringLiteral("w:r"));
    const auto lines = text.split(QLatin1Char('\n'));
    for (int line = 0; line < lines.size(); ++line) {
        if (line > 0) writer.writeEmptyElement(QStringLiteral("w:br"));
        const auto parts = lines[line].split(QLatin1Char('\t'));
        for (int part = 0; part < parts.size(); ++part) {
            if (part > 0) writer.writeEmptyElement(QStringLiteral("w:tab"));
            writer.writeStartElement(QStringLiteral("w:t"));
            writer.writeAttribute(QStringLiteral("xml:space"), QStringLiteral("preserve"));
            writer.writeCharacters(parts[part]);
            writer.writeEndElement();
        }
    }
    writer.writeEndElement();
}
QString styleId(const QString& kind)
{
    return QStringLiteral("SF_") + kind;
}
QByteArray styles(const ExportDocument& document)
{
    return xml([&](QXmlStreamWriter& writer) {
        writer.writeStartElement(QStringLiteral("w:styles"));
        writer.writeNamespace(wordNamespace, QStringLiteral("w"));
        const QStringList kinds = {"Normal", "title", "meta", "episode", "section", "scene_heading",
            "unstructured_text", "scene_description", "action", "character", "dialogue", "parenthetical",
            "narration", "voice_over", "sound_effect", "music", "transition", "note"};
        for (const auto& kind : kinds) {
            writer.writeStartElement(QStringLiteral("w:style"));
            writer.writeAttribute(QStringLiteral("w:type"), QStringLiteral("paragraph"));
            writer.writeAttribute(QStringLiteral("w:styleId"), kind == QStringLiteral("Normal") ? kind : styleId(kind));
            if (kind == QStringLiteral("Normal")) writer.writeAttribute(QStringLiteral("w:default"), QStringLiteral("1"));
            valueElement(writer, QStringLiteral("name"), kind);
            if (kind != QStringLiteral("Normal")) valueElement(writer, QStringLiteral("basedOn"), QStringLiteral("Normal"));
            writer.writeStartElement(QStringLiteral("w:pPr"));
            writer.writeEmptyElement(QStringLiteral("w:spacing"));
            writer.writeAttribute(QStringLiteral("w:after"), QStringLiteral("120"));
            writer.writeAttribute(QStringLiteral("w:line"), QStringLiteral("300"));
            writer.writeAttribute(QStringLiteral("w:lineRule"), QStringLiteral("auto"));
            const bool heading = kind == QStringLiteral("episode") || kind == QStringLiteral("scene_heading") || kind == QStringLiteral("section");
            if (heading) {
                valueElement(writer, QStringLiteral("outlineLvl"), kind == QStringLiteral("scene_heading") ? QStringLiteral("1") : QStringLiteral("0"));
                writer.writeEmptyElement(QStringLiteral("w:keepNext"));
            }
            if (kind == QStringLiteral("character")) writer.writeEmptyElement(QStringLiteral("w:keepNext"));
            if (kind == QStringLiteral("transition")) valueElement(writer, QStringLiteral("jc"), QStringLiteral("right"));
            if (document.templateId == QStringLiteral("screenplay")
                && (kind == QStringLiteral("dialogue") || kind == QStringLiteral("character") || kind == QStringLiteral("parenthetical"))) {
                writer.writeEmptyElement(QStringLiteral("w:ind"));
                writer.writeAttribute(QStringLiteral("w:left"), kind == QStringLiteral("character") ? QStringLiteral("2400") : QStringLiteral("1200"));
                writer.writeAttribute(QStringLiteral("w:right"), QStringLiteral("1200"));
            }
            writer.writeEndElement();
            writer.writeStartElement(QStringLiteral("w:rPr"));
            writer.writeEmptyElement(QStringLiteral("w:rFonts"));
            writer.writeAttribute(QStringLiteral("w:ascii"), QStringLiteral("Calibri"));
            writer.writeAttribute(QStringLiteral("w:hAnsi"), QStringLiteral("Calibri"));
            writer.writeAttribute(QStringLiteral("w:eastAsia"), QStringLiteral("Microsoft YaHei"));
            valueElement(writer, QStringLiteral("sz"), kind == QStringLiteral("title") ? QStringLiteral("36") : heading ? QStringLiteral("26") : QStringLiteral("22"));
            if (heading || kind == QStringLiteral("title") || kind == QStringLiteral("character")) writer.writeEmptyElement(QStringLiteral("w:b"));
            if (kind == QStringLiteral("parenthetical")) writer.writeEmptyElement(QStringLiteral("w:i"));
            writer.writeEndElement();
            writer.writeEndElement();
        }
        writer.writeEndElement();
    });
}
}

bool writeDocx(const ExportDocument& document, const QString& path, QString* error)
{
    if (QFileInfo::exists(path)) { *error = QStringLiteral("输出位置已有文件，不会覆盖。"); return false; }
    QMap<QString, QByteArray> parts;
    parts.insert(QStringLiteral("[Content_Types].xml"), xml([](QXmlStreamWriter& writer) {
        writer.writeStartElement(QStringLiteral("Types"));
        writer.writeDefaultNamespace(QStringLiteral("http://schemas.openxmlformats.org/package/2006/content-types"));
        for (const auto& pair : QList<QPair<QString, QString>>{{"rels", "application/vnd.openxmlformats-package.relationships+xml"}, {"xml", "application/xml"}}) {
            writer.writeEmptyElement(QStringLiteral("Default"));
            writer.writeAttribute(QStringLiteral("Extension"), pair.first);
            writer.writeAttribute(QStringLiteral("ContentType"), pair.second);
        }
        for (const auto& pair : QList<QPair<QString, QString>>{{"document", "document.main"}, {"styles", "styles"}, {"footer1", "footer"}}) {
            writer.writeEmptyElement(QStringLiteral("Override"));
            writer.writeAttribute(QStringLiteral("PartName"), QStringLiteral("/word/%1.xml").arg(pair.first));
            writer.writeAttribute(QStringLiteral("ContentType"), QStringLiteral("application/vnd.openxmlformats-officedocument.wordprocessingml.%1+xml").arg(pair.second));
        }
        writer.writeEndElement();
    }));
    const auto relationships = [](const QList<QStringList>& items) {
        return xml([&](QXmlStreamWriter& writer) {
            writer.writeStartElement(QStringLiteral("Relationships"));
            writer.writeDefaultNamespace(QStringLiteral("http://schemas.openxmlformats.org/package/2006/relationships"));
            for (const auto& item : items) {
                writer.writeEmptyElement(QStringLiteral("Relationship"));
                writer.writeAttribute(QStringLiteral("Id"), item[0]);
                writer.writeAttribute(QStringLiteral("Type"), relationshipNamespace + QLatin1Char('/') + item[1]);
                writer.writeAttribute(QStringLiteral("Target"), item[2]);
            }
            writer.writeEndElement();
        });
    };
    parts.insert(QStringLiteral("_rels/.rels"), relationships({{"rId1", "officeDocument", "word/document.xml"}}));
    parts.insert(QStringLiteral("word/_rels/document.xml.rels"), relationships({{"rStyles", "styles", "styles.xml"}, {"rFooter", "footer", "footer1.xml"}}));
    parts.insert(QStringLiteral("word/styles.xml"), styles(document));
    parts.insert(QStringLiteral("word/document.xml"), xml([&](QXmlStreamWriter& writer) {
        writer.writeStartElement(QStringLiteral("w:document"));
        writer.writeNamespace(wordNamespace, QStringLiteral("w"));
        writer.writeNamespace(relationshipNamespace, QStringLiteral("r"));
        writer.writeStartElement(QStringLiteral("w:body"));
        for (const auto& paragraph : document.paragraphs) {
            writer.writeStartElement(QStringLiteral("w:p"));
            writer.writeStartElement(QStringLiteral("w:pPr"));
            valueElement(writer, QStringLiteral("pStyle"), styleId(paragraph.kind));
            if (paragraph.pageBreakBefore) writer.writeEmptyElement(QStringLiteral("w:pageBreakBefore"));
            writer.writeEndElement();
            textRun(writer, paragraph.text);
            writer.writeEndElement();
        }
        writer.writeStartElement(QStringLiteral("w:sectPr"));
        writer.writeEmptyElement(QStringLiteral("w:footerReference"));
        writer.writeAttribute(QStringLiteral("w:type"), QStringLiteral("default"));
        writer.writeAttribute(QStringLiteral("r:id"), QStringLiteral("rFooter"));
        writer.writeEmptyElement(QStringLiteral("w:pgSz"));
        writer.writeAttribute(QStringLiteral("w:w"), QStringLiteral("11906"));
        writer.writeAttribute(QStringLiteral("w:h"), QStringLiteral("16838"));
        writer.writeEmptyElement(QStringLiteral("w:pgMar"));
        for (const auto& side : {"top", "right", "bottom", "left"}) writer.writeAttribute(QStringLiteral("w:") + QLatin1String(side), QStringLiteral("1134"));
        writer.writeAttribute(QStringLiteral("w:footer"), QStringLiteral("567"));
        writer.writeEndElement();
        writer.writeEndElement();
        writer.writeEndElement();
    }));
    parts.insert(QStringLiteral("word/footer1.xml"), xml([&](QXmlStreamWriter& writer) {
        writer.writeStartElement(QStringLiteral("w:ftr"));
        writer.writeNamespace(wordNamespace, QStringLiteral("w"));
        writer.writeStartElement(QStringLiteral("w:p"));
        writer.writeStartElement(QStringLiteral("w:pPr"));
        valueElement(writer, QStringLiteral("jc"), QStringLiteral("center"));
        writer.writeEndElement();
        textRun(writer, document.title + QStringLiteral(" · "));
        writer.writeStartElement(QStringLiteral("w:fldSimple"));
        writer.writeAttribute(QStringLiteral("w:instr"), QStringLiteral("PAGE"));
        textRun(writer, QStringLiteral("1"));
        writer.writeEndElement();
        writer.writeEndElement();
        writer.writeEndElement();
    }));
    int code = 0;
    for (const auto& bytes : parts) {
        if (bytes.size() > 8 * 1024 * 1024) {
            *error = QStringLiteral("DOCX 单部件超过 8 MiB，请按剧集拆分导出。"); return false;
        }
    }
    zip_t* archive = zip_open(path.toUtf8().constData(), ZIP_CREATE | ZIP_EXCL, &code);
    if (!archive) { *error = QStringLiteral("无法创建 DOCX 文件。"); return false; }
    for (auto part = parts.cbegin(); part != parts.cend(); ++part) {
        auto* source = zip_source_buffer(archive, part.value().constData(), static_cast<zip_uint64_t>(part.value().size()), 0);
        const auto index = source ? zip_file_add(archive, part.key().toUtf8().constData(), source, ZIP_FL_ENC_UTF_8) : -1;
        if (index < 0) {
            if (source) zip_source_free(source);
            zip_discard(archive);
            *error = QStringLiteral("写入 DOCX 部件失败。"); return false;
        }
        // 不压缩高度重复的剧本文字，确保生成包可通过自身读取器的膨胀比保护。
        if (zip_set_file_compression(archive, static_cast<zip_uint64_t>(index), ZIP_CM_STORE, 0) != 0) {
            zip_discard(archive);
            *error = QStringLiteral("无法设置 DOCX 部件编码。"); return false;
        }
    }
    if (zip_close(archive) != 0) {
        zip_discard(archive);
        *error = QStringLiteral("保存 DOCX 文件失败。"); return false;
    }
    return true;
}

} // 命名空间 sceneforge::documents
