#include "fountainreader.h"

#include <QFile>
#include <QRegularExpression>

namespace sceneforge::documents {
namespace {
QString unescape(const QString& text)
{
    QString result;
    const QString escaped = QStringLiteral("@#!*_$~`+=.><\\/");
    for (qsizetype i = 0; i < text.size(); ++i) {
        if (text[i] == QLatin1Char('\\') && i + 1 < text.size() && escaped.contains(text[i + 1])) ++i;
        result += text[i];
    }
    return result;
}

bool characterCue(const QString& text)
{
    if (text.startsWith(QLatin1Char('@'))) return text.size() > 1;
    const auto name = text.section(QLatin1Char('('), 0, 0).trimmed();
    bool letter = false;
    for (const auto ch : name) {
        if (ch.isLower()) return false;
        letter = letter || ch.isUpper();
    }
    return letter && !QStringLiteral("!.>~=#\\").contains(text.front());
}

class Parser {
public:
    FountainReadResult result;

    void add(const QString& type, const QString& text, const QString& original, int line,
             bool included = true, QString notice = {})
    {
        if (!result.errorCode.isEmpty()) return;
        if (result.blocks.size() >= 5000 || text.size() > 1000000) {
            result.errorCode = QStringLiteral("fountain_preview_limit"); return;
        }
        static const QRegularExpression emphasis(QStringLiteral(R"((?<!\\)[*_])"));
        if (emphasis.match(text).hasMatch()) {
            if (!notice.isEmpty()) notice += QStringLiteral("；");
            notice += QStringLiteral("强调样式未转换，标记保留为文字");
        }
        if (original.contains(QLatin1Char('\t'))) {
            if (!notice.isEmpty()) notice += QStringLiteral("；");
            notice += QStringLiteral("缩进制表符保留，版式须核对");
        }
        if (!notice.isEmpty() && !result.warnings.contains(QStringLiteral("fountain_review")))
            result.warnings.append(QStringLiteral("fountain_review"));
        result.blocks.append(QVariantMap{{"type", type}, {"text", unescape(text)}, {"original", original},
            {"location", QStringLiteral("第 %1 行起").arg(line)}, {"notice", notice},
            {"included", included}, {"special", !notice.isEmpty()}});
    }

    void chunk(const QStringList& lines, int line, bool first)
    {
        const auto raw = lines.join(QLatin1Char('\n'));
        const auto head = lines.first().trimmed();
        static const QRegularExpression title(QStringLiteral(
            "^(Title|Credit|Authors?|Source|Notes|Draft date|Date|Contact|Copyright|Revision):"),
            QRegularExpression::CaseInsensitiveOption);
        static const QRegularExpression scene(QStringLiteral("^(INT\\.?/EXT|I\\.?/E|INT|EXT|EST)[. ].+"),
            QRegularExpression::CaseInsensitiveOption);
        if ((first && title.match(head).hasMatch()) || head.startsWith(QLatin1Char('#'))
            || head.startsWith(QLatin1Char('='))) {
            add("unstructured_text", raw, raw, line, false,
                QStringLiteral("标题页、大纲或分页标记：保留供核对，默认不加入剧本正文"));
            return;
        }
        if (raw.contains(QStringLiteral("[[")) || raw.contains(QStringLiteral("]]"))
            || raw.contains(QStringLiteral("/*")) || raw.contains(QStringLiteral("*/"))) {
            add("unstructured_text", raw, raw, line, false,
                QStringLiteral("注释/删稿或混合正文：整段保留且默认排除，请手工提取需要的正文"));
            return;
        }
        if (head.startsWith(QLatin1Char('!'))) {
            auto text = lines;
            const auto marker = text[0].indexOf(QLatin1Char('!'));
            text[0].remove(marker, 1);
            add("action", text.join(QLatin1Char('\n')), raw, line); return;
        }
        if (head.startsWith(QLatin1Char('~')) || (head.startsWith(QLatin1Char('>')) && head.endsWith(QLatin1Char('<')))) {
            add("action", raw, raw, line, true, QStringLiteral("歌词/居中版式未转换，语法标记保留为文字")); return;
        }
        const bool forcedScene = head.size() > 1 && head[0] == QLatin1Char('.') && head[1].isLetterOrNumber();
        if (scene.match(head).hasMatch() || forcedScene) {
            add(lines.size() == 1 ? "scene_heading" : "unstructured_text", forcedScene ? raw.mid(raw.indexOf('.') + 1) : raw,
                raw, line, true, lines.size() > 1 ? QStringLiteral("场景标题与后续文字没有空行分隔，请拆分校正")
                : head.contains(QLatin1Char('#')) ? QStringLiteral("场景编号保留在标题文字中，不建立独立编号字段") : QString());
            return;
        }
        if (lines.size() == 1 && (head.startsWith(QLatin1Char('>'))
            || (head == head.toUpper() && head.endsWith(QStringLiteral(" TO:"))))) {
            add("transition", head.startsWith('>') ? head.mid(1).trimmed() : head, raw, line); return;
        }
        if (characterCue(head) && lines.size() > 1) {
            auto cue = head.startsWith('@') ? head.mid(1).trimmed() : head;
            const bool dual = cue.endsWith('^');
            if (dual) cue.chop(1);
            const auto notice = dual ? QStringLiteral("双人对白转为顺序段落，同步关系仅保留在原件") : QString();
            add("character", cue.trimmed(), lines.first(), line, true, notice);
            QStringList dialogue;
            int start = line + 1;
            for (qsizetype i = 1; i < lines.size(); ++i) {
                const auto current = lines[i].trimmed();
                if (current.startsWith('(') && current.endsWith(')')) {
                    if (!dialogue.isEmpty()) { add("dialogue", dialogue.join('\n'), dialogue.join('\n'), start, true, notice); dialogue.clear(); }
                    add("parenthetical", current, lines[i], line + static_cast<int>(i), true, notice);
                    start = line + static_cast<int>(i) + 1;
                } else {
                    if (dialogue.isEmpty()) start = line + static_cast<int>(i);
                    dialogue.append(lines[i]);
                }
            }
            if (!dialogue.isEmpty()) add("dialogue", dialogue.join('\n'), dialogue.join('\n'), start, true, notice);
            return;
        }
        add("action", raw, raw, line, true, head.startsWith('@')
            ? QStringLiteral("孤立角色提示没有对白，先作为动作文字保留，请校正") : QString());
    }
};
}

FountainReadResult readFountain(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {{}, {}, QStringLiteral("fountain_unreadable")};
    if (file.size() > 8 * 1024 * 1024) return {{}, {}, QStringLiteral("fountain_size_limit")};
    auto bytes = file.read(8 * 1024 * 1024);
    if (file.error() != QFileDevice::NoError || !file.atEnd()) return {{}, {}, QStringLiteral("fountain_unreadable")};
    if (bytes.startsWith(QByteArray::fromHex("efbbbf"))) bytes.remove(0, 3);
    auto text = QString::fromUtf8(bytes);
    if (text.toUtf8() != bytes) return {{}, {}, QStringLiteral("fountain_invalid_utf8")};
    if (text.size() > 4000000) return {{}, {}, QStringLiteral("fountain_text_limit")};
    for (const auto ch : text) {
        if ((ch.unicode() < 32 && ch != '\n' && ch != '\r' && ch != '\t')
            || ch.unicode() == 0xfffe || ch.unicode() == 0xffff)
            return {{}, {}, QStringLiteral("fountain_control_character")};
    }
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    const auto lines = text.split(QLatin1Char('\n'));
    Parser parser;
    parser.result.warnings.append(QStringLiteral("fountain_subset"));
    QStringList chunk;
    int start = 1;
    bool first = true;
    bool note = false;
    bool boneyard = false;
    for (qsizetype i = 0; i < lines.size(); ++i) {
        const auto& line = lines[i];
        // 跨空行的注释和删稿作为整体保留，不能把隐藏文字误识别为正式对白。
        for (qsizetype j = 0; j + 1 < line.size(); ++j) {
            const auto pair = line.mid(j, 2);
            if (!boneyard && !note && pair == QStringLiteral("[[")) { note = true; ++j; }
            else if (note && pair == QStringLiteral("]]")) { note = false; ++j; }
            else if (!note && !boneyard && pair == QStringLiteral("/*")) { boneyard = true; ++j; }
            else if (boneyard && pair == QStringLiteral("*/")) { boneyard = false; ++j; }
        }
        if (line.trimmed().isEmpty() && line != QStringLiteral("  ") && !note && !boneyard) {
            if (!chunk.isEmpty()) { parser.chunk(chunk, start, first); first = false; chunk.clear(); }
        } else {
            if (chunk.isEmpty()) start = static_cast<int>(i) + 1;
            chunk.append(line);
        }
        if (!parser.result.errorCode.isEmpty()) break;
    }
    if (!chunk.isEmpty() && parser.result.errorCode.isEmpty()) parser.chunk(chunk, start, first);
    if (note || boneyard) parser.result.warnings.append(QStringLiteral("fountain_unclosed_comment"));
    if (!parser.result.errorCode.isEmpty()) { parser.result.blocks.clear(); parser.result.warnings.clear(); }
    return parser.result;
}

} // 命名空间 sceneforge::documents
