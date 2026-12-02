#include "importstructuresuggestions.h"

#include <QRegularExpression>
#include <QSet>

namespace sceneforge::documents {
namespace {
QVariantMap candidate(const QString& type, const QString& text)
{
    return {{"type", type}, {"text", text}};
}
}

QVariantList suggestImportStructure(const QVariantList& blocks)
{
    static const QRegularExpression heading(QStringLiteral(
        "^(?:(?:INT\\.?|EXT\\.?|INT\\.?/EXT\\.?)[ \\t]+|(?:内景|外景|内外景|内|外)[ .．：:、]+).+"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression numberedScene(QStringLiteral("^(?:第[一二三四五六七八九十百零〇0-9]+场|场次[ \\t]*[0-9]+)[ .．：:、 \\t]+.+"));
    static const QRegularExpression speaker(QStringLiteral("^([\\p{L}][\\p{L} .·'’-]{0,23})[：:](.+)$"));
    static const QSet<QString> nonSpeakers{
        QStringLiteral("作品名"), QStringLiteral("标题"), QStringLiteral("作者"), QStringLiteral("主题"),
        QStringLiteral("时间"), QStringLiteral("地点"), QStringLiteral("场景"), QStringLiteral("场次"),
        QStringLiteral("角色"), QStringLiteral("人物"), QStringLiteral("备注"), QStringLiteral("版本"),
        QStringLiteral("剧情"), QStringLiteral("梗概"), QStringLiteral("简介"), QStringLiteral("大纲"),
        QStringLiteral("title"), QStringLiteral("author"), QStringLiteral("date"), QStringLiteral("note")};
    QVariantList suggestions;
    for (qsizetype i = 0; i < blocks.size(); ++i) {
        const auto row = blocks[i].toMap();
        if (!row.value("included").toBool() || row.value("special").toBool()
            || row.value("reviewed").toBool() || row.value("type") != QStringLiteral("unstructured_text")) continue;
        const auto original = row.value("text").toString();
        const auto text = original.trimmed();
        // 多行、修订和含未知结构的内容须先手工整理，不推断跨行阅读顺序。
        if (text.isEmpty() || text.contains('\n') || text.contains('\r') || text.size() > 4000) continue;
        QVariantList parts;
        QString reason;
        if (heading.match(text).hasMatch() || numberedScene.match(text).hasMatch()) {
            parts.append(candidate(QStringLiteral("scene_heading"), original));
            reason = QStringLiteral("匹配明确的内外景或场次标题；地点和顺序仍需核对。");
        } else if (QStringList{QStringLiteral("切至："), QStringLiteral("切至:"), QStringLiteral("淡入："),
                   QStringLiteral("淡出："), QStringLiteral("CUT TO:"), QStringLiteral("FADE IN:"),
                   QStringLiteral("FADE OUT."), QStringLiteral("DISSOLVE TO:")}.contains(text.toUpper())) {
            parts.append(candidate(QStringLiteral("transition"), original));
            reason = QStringLiteral("匹配明确的转场标记。");
        } else {
            const auto match = speaker.match(text);
            if (!match.hasMatch() || nonSpeakers.contains(match.captured(1).trimmed().toCaseFolded())) continue;
            const auto name = match.captured(1).trimmed();
            const auto speech = match.captured(2);
            if (speech.trimmed().isEmpty()) continue;
            const QString type = name == QStringLiteral("旁白") ? QStringLiteral("narration")
                : name == QStringLiteral("画外音") ? QStringLiteral("voice_over")
                : name == QStringLiteral("音效") ? QStringLiteral("sound_effect")
                : name == QStringLiteral("音乐") ? QStringLiteral("music")
                : name == QStringLiteral("动作") ? QStringLiteral("action") : QString();
            if (!type.isEmpty()) {
                parts.append(candidate(type, original));
                reason = QStringLiteral("依据明确的文字前缀建议类型，保留整段文字。");
            } else {
                parts.append(candidate(QStringLiteral("character"), match.captured(1)));
                parts.append(candidate(QStringLiteral("dialogue"), speech));
                reason = QStringLiteral("按“名称：文字”提出角色与对白两段候选，冒号不进入候选正文。可能误识别普通说明，须核对；原始整段仍保留，不新增圣经角色。");
            }
        }
        suggestions.append(QVariantMap{{"row", i}, {"location", row.value("location")},
            {"original", original}, {"parts", parts}, {"reason", reason}});
    }
    return suggestions;
}

} // 命名空间 sceneforge::documents
