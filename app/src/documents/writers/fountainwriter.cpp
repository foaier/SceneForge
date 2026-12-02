#include "fountainwriter.h"

#include <QFileInfo>
#include <QMap>
#include <QSaveFile>

namespace sceneforge::documents {
namespace {
QString escaped(QString text)
{
    text.replace(QStringLiteral("\\"), QStringLiteral("\\\\"));
    text.replace(QStringLiteral("*"), QStringLiteral("\\*"));
    text.replace(QStringLiteral("_"), QStringLiteral("\\_"));
    return text;
}
bool singleLine(const QString& text) { return !text.contains('\n') && !text.trimmed().isEmpty(); }
bool commentMarker(const QString& text)
{
    return text.contains(QStringLiteral("[[")) || text.contains(QStringLiteral("]]"))
        || text.contains(QStringLiteral("/*")) || text.contains(QStringLiteral("*/"));
}
}

FountainOutput formatFountain(const ExportDocument& document)
{
    FountainOutput result;
    if (!singleLine(document.title) || document.author.contains('\n') || commentMarker(document.title)
        || commentMarker(document.author)) {
        result.error = QStringLiteral("Fountain 标题和作者须为单行，且不能包含注释/删稿标记；请调整或使用 DOCX。"); return result;
    }
    result.text = QStringLiteral("Title: ") + escaped(document.title) + QLatin1Char('\n');
    if (!document.author.isEmpty()) result.text += QStringLiteral("Author: ") + escaped(document.author) + QLatin1Char('\n');
    result.text += QLatin1Char('\n');
    bool dialogue = false;
    const QMap<QString, QString> labels = {{"unstructured_text", "自由文本"}, {"scene_description", "场景描述"},
        {"narration", "旁白"}, {"voice_over", "画外音"}, {"sound_effect", "音效"}, {"music", "音乐"},
        {"meta", "版本信息"}, {"note", "交付备注"}, {"character", "角色"}, {"dialogue", "对白"}, {"parenthetical", "括号提示"}};
    const auto warn = [&](qsizetype index, const QString& message) {
        result.warnings.append(QStringLiteral("第 %1 段：%2").arg(index + 1).arg(message));
    };
    for (qsizetype i = 0; i < document.paragraphs.size(); ++i) {
        const auto& paragraph = document.paragraphs[i];
        const auto& kind = paragraph.kind;
        const auto& raw = paragraph.text;
        if (kind == QStringLiteral("title") && i == 0) continue;
        if (commentMarker(raw)) {
            result.error = QStringLiteral("第 %1 段含 Fountain 注释/删稿标记，直接转换可能隐藏正文；请调整该段或选择 DOCX。").arg(i + 1);
            result.text.clear(); return result;
        }
        if (raw.trimmed().isEmpty()) { warn(i, QStringLiteral("空段不保留页面间距")); continue; }
        auto text = escaped(raw);
        if (raw.contains(QStringLiteral("\n\n")) || raw.trimmed() != raw)
            warn(i, QStringLiteral("段落空行或首尾空白可能按 Fountain 语法重新分段/排版"));
        const bool nextDialogue = i + 1 < document.paragraphs.size()
            && (document.paragraphs[i + 1].kind == QStringLiteral("dialogue") || document.paragraphs[i + 1].kind == QStringLiteral("parenthetical"));
        if (kind == QStringLiteral("character") && singleLine(raw) && !raw.trimmed().endsWith('^') && nextDialogue) {
            result.text += QStringLiteral("\n@") + text.trimmed() + QLatin1Char('\n');
            dialogue = true; continue;
        }
        if (kind == QStringLiteral("dialogue") && dialogue) {
            bool ambiguous = false;
            for (const auto& line : raw.split('\n')) {
                const auto value = line.trimmed();
                ambiguous = ambiguous || value.isEmpty() || (value.startsWith('(') && value.endsWith(')'));
            }
            if (!ambiguous) { result.text += text + QLatin1Char('\n'); continue; }
        }
        if (kind == QStringLiteral("parenthetical") && dialogue && singleLine(raw)
            && raw.trimmed().startsWith('(') && raw.trimmed().endsWith(')')) {
            result.text += text.trimmed() + QLatin1Char('\n'); continue;
        }
        dialogue = false;
        if (kind == QStringLiteral("episode") || kind == QStringLiteral("section")) {
            if (!singleLine(raw)) { result.error = QStringLiteral("分集/附录标题包含换行，无法作为 Fountain 大纲标题；请调整或使用 DOCX。"); result.text.clear(); return result; }
            result.text += QStringLiteral("\n# ") + text + QStringLiteral("\n\n");
            warn(i, QStringLiteral("分集/附录标题转换为大纲节点，部分软件打印时不显示"));
        } else if (kind == QStringLiteral("scene_heading") && singleLine(raw) && raw.trimmed().front().isLetterOrNumber()) {
            result.text += QStringLiteral("\n.") + text.trimmed() + QStringLiteral("\n\n");
        } else if (kind == QStringLiteral("transition") && singleLine(raw) && !raw.trimmed().endsWith('<')) {
            const bool automatic = raw.trimmed() == raw.trimmed().toUpper() && raw.trimmed().endsWith(QStringLiteral(" TO:"));
            result.text += (automatic ? QStringLiteral("\n") : QStringLiteral("\n> ")) + text.trimmed() + QStringLiteral("\n\n");
        } else {
            const auto label = labels.value(kind);
            if (kind != QStringLiteral("action")) warn(i, QStringLiteral("该段落类型或上下文无法无损交换，转换为带类型说明的动作段落"));
            if (!label.isEmpty()) text.prepend(label + QStringLiteral("："));
            else if (kind != QStringLiteral("action")) text.prepend(kind + QStringLiteral("："));
            // 每个空行分隔的段落都强制为动作，避免后续大写行变成角色/对白。
            const auto lines = text.split('\n');
            result.text += QLatin1Char('\n');
            bool start = true;
            for (const auto& line : lines) {
                if (line.trimmed().isEmpty()) { result.text += QLatin1Char('\n'); start = true; }
                else { if (start) result.text += QLatin1Char('!'); result.text += line + QLatin1Char('\n'); start = false; }
            }
            result.text += QLatin1Char('\n');
        }
    }
    if (result.text.toUtf8().size() > 8 * 1024 * 1024) {
        result.error = QStringLiteral("Fountain 输出超过 8 MiB，请按剧集拆分。"); result.text.clear();
    }
    return result;
}

bool writeFountain(const ExportDocument& document, const QString& path, QString* error)
{
    const auto output = formatFountain(document);
    if (!output.error.isEmpty()) { *error = output.error; return false; }
    if (QFileInfo::exists(path)) { *error = QStringLiteral("输出位置已有文件，不会覆盖。"); return false; }
    QSaveFile file(path);
    const auto bytes = output.text.toUtf8();
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        *error = QStringLiteral("无法保存 Fountain 文件。"); return false;
    }
    return true;
}

} // 命名空间 sceneforge::documents
