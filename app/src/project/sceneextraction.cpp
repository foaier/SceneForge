#include "sceneextraction.h"
#include <QRegularExpression>

namespace sceneforge::project {
QVariantMap suggestSceneBreakdown(const QList<ScriptBlockDraft>& blocks,
                                  const QList<BibleItemDraft>& bible)
{
    SceneBreakdown result;
    QStringList characters, props, actions, headings, evidence;
    QString all;
    for (const auto& block : blocks) {
        all += block.text + QLatin1Char('\n');
        if (block.blockType == QStringLiteral("scene_heading")) headings.append(block.text.trimmed());
        if (block.blockType == QStringLiteral("character") && !block.text.trimmed().isEmpty())
            characters.append(block.text.trimmed());
        if (block.blockType == QStringLiteral("action") || block.blockType == QStringLiteral("scene_description"))
            actions.append(block.text);
        evidence.append(QStringLiteral("%1 · %2\n%3").arg(block.id, block.blockType, block.text));
    }
    // 只识别明确的标题形态；其他写法保留原文供人工校正。
    static const QRegularExpression heading(QStringLiteral("^(INT\\.?/EXT\\.?|INT\\.?|EXT\\.?|内外景|内景|外景|内|外)\\s*[.．：:]?\\s+(.+?)\\s+[-—–]\\s+(.+)$"), QRegularExpression::CaseInsensitiveOption);
    if (headings.size() == 1) {
        const auto match = heading.match(headings.first());
        if (match.hasMatch()) {
            const auto prefix = match.captured(1).toUpper();
            result.setting = prefix.contains('/') || prefix == QStringLiteral("内外景") ? QStringLiteral("mixed")
                : prefix.startsWith(QStringLiteral("INT")) || prefix.startsWith(QStringLiteral("内")) ? QStringLiteral("interior") : QStringLiteral("exterior");
            result.location = match.captured(2).trimmed();
            result.timeOfDay = match.captured(3).trimmed();
        }
    }
    for (const auto& item : bible) {
        if (item.name.trimmed().isEmpty() || !all.contains(item.name)) continue;
        if (item.itemType == QStringLiteral("prop")) props.append(item.name);
        if (item.itemType == QStringLiteral("character")) characters.append(item.name);
    }
    characters.removeDuplicates(); props.removeDuplicates();
    result.characters = characters.join(QStringLiteral("\n"));
    result.props = props.join(QStringLiteral("\n"));
    result.actionSummary = actions.join(QStringLiteral("\n"));
    auto values = sceneBreakdownToJson(result).toVariantMap();
    QStringList notices{
        QStringLiteral("所有结果均为待核对候选。角色/道具来自角色段落或设定名称的字面命中，不能判断是否真实出场，也不会自动建立身份关联。"),
        QStringLiteral("动作摘要暂时保留动作/场景描述原文；情绪目标无法可靠推断，留待人工填写。采用候选只修改窗口草稿，应用后才保存场次信息。")};
    if (headings.size() != 1 || result.location.isEmpty()) notices.append(QStringLiteral("标题缺失、多标题或写法不明确，地点、时间与内外景需要人工确认。"));
    return {{"values", values}, {"evidence", evidence.join(QStringLiteral("\n\n"))}, {"warnings", notices}};
}
} // 命名空间 sceneforge::project
