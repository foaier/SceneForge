#include "exportdocument.h"

#include <QSet>
#include <QVariantList>

namespace sceneforge::documents {
namespace {
bool validText(const QString& text)
{
    if (QString::fromUtf8(text.toUtf8()) != text) return false;
    for (const auto character : text) {
        if ((character.unicode() < 32 && character != QLatin1Char('\n') && character != QLatin1Char('\t'))
            || character.unicode() == 0xfffe || character.unicode() == 0xffff) return false;
    }
    return true;
}
}

QVariantMap ExportDocument::toVariant() const
{
    QVariantList rows;
    for (const auto& row : paragraphs) rows.append(QVariantMap{
        {"kind", row.kind}, {"text", row.text}, {"pageBreakBefore", row.pageBreakBefore}});
    return {{"version", 1}, {"title", title}, {"author", author}, {"template", templateId}, {"paragraphs", rows}};
}

bool ExportDocument::fromVariant(const QVariantMap& data, ExportDocument* result, QString* error)
{
    static const QSet<QString> kinds = {"title", "meta", "episode", "section", "scene_heading",
        "unstructured_text", "scene_description", "action", "character", "dialogue", "parenthetical",
        "narration", "voice_over", "sound_effect", "music", "transition", "note"};
    ExportDocument next;
    next.title = data.value("title").toString();
    next.author = data.value("author").toString();
    next.templateId = data.value("template").toString();
    const auto rows = data.value("paragraphs").toList();
    if (data.value("version").toInt() != 1 || next.title.trimmed().isEmpty() || rows.isEmpty()
        || rows.size() > 10000 || !validText(next.title) || !validText(next.author)
        || (next.templateId != QStringLiteral("short_drama") && next.templateId != QStringLiteral("screenplay")
            && next.templateId != QStringLiteral("plain"))) {
        *error = QStringLiteral("导出快照无效或超过当前范围。"); return false;
    }
    qsizetype characters = next.title.size() + next.author.size();
    for (const auto& entry : rows) {
        const auto row = entry.toMap();
        ExportParagraph paragraph{row.value("kind").toString(), row.value("text").toString(), row.value("pageBreakBefore").toBool()};
        characters += paragraph.text.size();
        if (!kinds.contains(paragraph.kind) || !validText(paragraph.text) || characters > 4000000) {
            *error = QStringLiteral("导出内容包含不支持的段落、控制字符或超过 400 万字符。"); return false;
        }
        next.paragraphs.append(paragraph);
    }
    *result = next;
    return true;
}

} // 命名空间 sceneforge::documents
