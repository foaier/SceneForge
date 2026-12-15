#include "scriptexportbuilder.h"
#include "biblecatalog.h"
#include "../documents/exportdocument.h"
#include "../documents/writers/fountainwriter.h"
#include "../documents/writers/fdxwriter.h"

#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>

namespace sceneforge::project {
namespace {
QString fieldLabel(const QString& key)
{
    static const QMap<QString, QString> labels = {
        {"corePromise", "核心承诺"}, {"intendedAudience", "目标观众"}, {"appeal", "吸引力"}, {"overallTone", "整体基调"},
        {"rule", "规则"}, {"consequence", "后果"}, {"exceptions", "例外"}, {"timePeriod", "时代"}, {"socialContext", "社会背景"},
        {"technologyLevel", "技术水平"}, {"identity", "身份"}, {"goal", "目标"}, {"motivation", "动机"}, {"conflict", "冲突"},
        {"experience", "经历"}, {"personality", "性格"}, {"speechStyle", "说话方式"}, {"appearance", "外貌"},
        {"costume", "常用服装"}, {"hairstyle", "发型"}, {"ageAppearance", "年龄感"},
        {"bodyType", "体态"}, {"signatureFeatures", "标志特征"}, {"relationships", "人物关系"},
        {"growth", "成长"}, {"function", "作用"}, {"timeConditions", "时间条件"}, {"visualFeatures", "视觉特征"},
        {"availableProps", "可用道具"}, {"limitations", "限制"}, {"parties", "关系双方"}, {"relationshipType", "关系类型"},
        {"history", "历史"}, {"tension", "张力"}, {"change", "变化"}, {"owner", "持有者"}, {"constraints", "约束"},
        {"palette", "配色"}, {"style", "风格"}, {"lighting", "光照"}, {"camera", "镜头"}, {"references", "参考说明"},
        {"fact", "事实"}, {"scope", "范围"}, {"verification", "核验说明"}, {"relatedItems", "关联条目"},
        {"sourceLanguage", "原文语言"}, {"targetLanguage", "目标语言"}, {"translatedTerm", "建议译名"},
        {"tone", "语气／用法"}, {"usageNotes", "语境备注"}};
    return labels.value(key, key);
}
QString scriptPrefix(const QString& type, const QString& templateId)
{
    static const QMap<QString, QString> labels = {{"unstructured_text", "自由文本"}, {"scene_heading", "场景"},
        {"scene_description", "场景描述"}, {"action", "动作"}, {"character", "角色"}, {"dialogue", "对白"},
        {"parenthetical", "括号提示"}, {"narration", "旁白"}, {"voice_over", "画外音"},
        {"sound_effect", "音效"}, {"music", "音乐"}, {"transition", "转场"}};
    if (templateId == QStringLiteral("plain")) return QStringLiteral("[%1] ").arg(labels.value(type, type));
    if (templateId == QStringLiteral("short_drama") && type != QStringLiteral("unstructured_text")
        && type != QStringLiteral("scene_heading")) return labels.value(type, type) + QStringLiteral("：");
    if (type == QStringLiteral("narration") || type == QStringLiteral("voice_over")
        || type == QStringLiteral("sound_effect") || type == QStringLiteral("music")) return labels.value(type) + QStringLiteral("：");
    return {};
}
}

QString exportVersionLabel(const QString& type, const QString& status, const QString& language)
{
    static const QMap<QString, QString> types = {{"current", "当前稿"}, {"original", "原稿"}, {"translation", "译稿"},
        {"generated_candidate", "生成候选"}, {"user_edit", "用户编辑稿"}, {"confirmed", "已确认稿"}, {"archived", "归档稿"}};
    static const QMap<QString, QString> states = {{"draft", "草稿"}, {"confirmed", "已确认"}, {"candidate", "候选"},
        {"suggestion", "建议"}, {"archived", "已归档"}};
    return QStringLiteral("%1 · %2 · %3").arg(types.value(type, type), language, states.value(status, status));
}

QVariantMap buildScriptExport(const ProjectDraft& draft, const QString& title,
                             const QVariantMap& options, QString* error)
{
    const auto scope = options.value("scope").toString();
    if (scope != QStringLiteral("project") && scope != QStringLiteral("episode")) {
        *error = QStringLiteral("请选择全剧或单集导出范围。"); return {};
    }
    const bool fountain = options.value("format").toString() == QStringLiteral("fountain");
    const bool fdx = options.value("format").toString() == QStringLiteral("fdx");
    const bool exchange = fountain || fdx;
    documents::ExportDocument document;
    document.title = title;
    document.author = options.value("author").toString();
    document.templateId = exchange ? QStringLiteral("plain") : options.value("template").toString();
    document.paragraphs.append({"title", title});
    if (!exchange && !document.author.trimmed().isEmpty()) document.paragraphs.append({"meta", QStringLiteral("作者：") + document.author});
    if (options.value("includeVersionInfo").toBool() && !options.value("edition").toString().trimmed().isEmpty())
        document.paragraphs.append({"meta", QStringLiteral("版本说明：") + options.value("edition").toString()});
    QStringList fields{fountain ? QStringLiteral("标题页、分集大纲标题、所选版本正文（无固定页码）")
        : QStringLiteral("作品名、剧集、所选版本正文、页码")};
    if (!document.author.trimmed().isEmpty()) fields.append(QStringLiteral("作者"));
    if (options.value("includeVersionInfo").toBool()) fields.append(QStringLiteral("版本类型、语言、状态与版本说明"));
    if (options.value("includeSceneNumbers").toBool()) fields.append(QStringLiteral("场次编号（按所选稿件场景标题顺序）"));
    QStringList warnings{QStringLiteral("PDF 为阅读/打印稿，未通过 PDF/UA 或屏幕阅读器验收；DOCX 可继续编辑，不保证与 PDF 分页一致。"),
        QStringLiteral("导出仅包含本次预览快照。不会自动翻译，不包含来源原件、历史记录或 AI 请求。")};
    if (fountain) warnings[0] = QStringLiteral("Fountain 使用基础文本语法，不保留分页、字体、稳定对象身份或版本关系；原始导入文件中的未支持扩展不会自动写回。逐段转换说明如下，正文预览即将写出的内容。");
    if (fdx) {
        fields[0] = QStringLiteral("标题页、所选版本正文、分集文字标记（无固定页码）");
        warnings[0] = QStringLiteral("FDX 使用六类基础段落。预览为带类型标签的可读内容，非 XML 原文；不保留分页、字体、修订、双人对白同步关系、稳定身份或原件扩展。场号选项写入标题文字，不创建原件 Number 属性。逐段降级说明如下。");
    }
    QVariantList selections;
    const auto versions = options.value("versionIds").toMap();
    int episodeNumber = 0;
    for (const auto& episode : draft.episodes) {
        if (scope == QStringLiteral("episode") && episode.id != options.value("episodeId").toString()) continue;
        const auto id = versions.value(episode.id).toString();
        if (id.isEmpty()) { *error = QStringLiteral("请为每个导出剧集明确选择语言版本。"); return {}; }
        const QList<ScriptBlockDraft>* blocks = &episode.scriptBlocks;
        auto language = episode.brief.language;
        auto type = QStringLiteral("current");
        auto status = episode.contentStatus;
        if (id != QStringLiteral("current")) {
            const auto version = std::find_if(episode.scriptVersions.cbegin(), episode.scriptVersions.cend(),
                [&](const auto& item) { return item.id == id; });
            if (version == episode.scriptVersions.cend()) {
                *error = QStringLiteral("所选语言版本已不存在，请重新选择；不会替换为当前稿。"); return {};
            }
            blocks = &version->blocks;
            language = version->language;
            type = version->versionType;
            status = version->contentStatus;
        }
        const auto label = exportVersionLabel(type, status, language);
        selections.append(QVariantMap{{"episodeId", episode.id}, {"episodeTitle", episode.title}, {"versionId", id}, {"label", label}});
        if (type == QStringLiteral("generated_candidate") || status == QStringLiteral("candidate")
            || status == QStringLiteral("suggestion")) warnings.append(episode.title + QStringLiteral("：选中内容仍为候选或建议，请核对交付用途。"));
        document.paragraphs.append({"episode", episode.title, episodeNumber > 0 || document.templateId == QStringLiteral("screenplay")});
        if (options.value("includeVersionInfo").toBool()) document.paragraphs.append({"meta", label});
        QStringList sceneTable;
        int sceneNumber = 0;
        for (const auto& block : *blocks) {
            QString text = block.text;
            if (block.blockType == QStringLiteral("scene_heading")) {
                ++sceneNumber;
                sceneTable.append(QStringLiteral("%1. %2").arg(sceneNumber).arg(text));
                if (options.value("includeSceneNumbers").toBool()) {
                    if (fountain) {
                        static const QRegularExpression number(QStringLiteral("\\s*#[A-Za-z0-9.-]+#\\s*$"));
                        if (number.match(text).hasMatch()) {
                            warnings.append(QStringLiteral("%1 · 场 %2：原有文字场号按本次所选稿件顺序重新编号；作品原文不变。")
                                .arg(episode.title).arg(sceneNumber));
                            text.remove(number);
                        }
                        text += QStringLiteral(" #%1#").arg(sceneNumber);
                    } else text = QStringLiteral("场 %1 · %2").arg(sceneNumber).arg(text);
                }
            }
            document.paragraphs.append({block.blockType, (exchange ? QString() : scriptPrefix(block.blockType, document.templateId)) + text});
        }
        if (options.value("includeScenes").toBool()) {
            document.paragraphs.append({"section", episode.title + QStringLiteral(" · 场次表")});
            document.paragraphs.append({"action", sceneTable.isEmpty() ? QStringLiteral("所选稿件没有场景标题。") : sceneTable.join(QLatin1Char('\n'))});
        }
        ++episodeNumber;
    }
    if (episodeNumber == 0) { *error = QStringLiteral("没有可导出的剧集。"); return {}; }
    if (options.value("includeScenes").toBool()) fields.append(QStringLiteral("场次表（取自所选稿件，不混入其他语言的场次大纲）"));
    const bool includeSettings = options.value("includeSettings").toBool();
    const bool includeCharacters = options.value("includeCharacters").toBool();
    if (includeSettings || includeCharacters) {
        warnings.append(QStringLiteral("设定与人物表使用作品当前内容和原有语言；不随所选剧本版本翻译或恢复为历史设定。参考文件路径和用途记录不导出。"));
        for (const bool characters : {false, true}) {
            if ((characters && !includeCharacters) || (!characters && !includeSettings)) continue;
            const auto section = characters ? QStringLiteral("人物表（作品当前内容）") : QStringLiteral("创作设定（作品当前内容）");
            fields.append(section);
            document.paragraphs.append({"section", section, true});
            for (const auto& item : draft.bibleItems) {
                if ((item.itemType == QStringLiteral("character")) != characters) continue;
                document.paragraphs.append({"scene_heading", item.name});
                document.paragraphs.append({"action", item.description});
                for (const auto& key : biblecatalog::detailFieldKeys(item.itemType)) {
                    const auto value = item.details.value(key).toString();
                    if (!value.trimmed().isEmpty()) document.paragraphs.append({"action", fieldLabel(key) + QStringLiteral("：") + value});
                }
            }
        }
    }
    if (options.value("includeNotes").toBool()) {
        fields.append(QStringLiteral("本次交付备注"));
        document.paragraphs.append({"section", QStringLiteral("交付备注")});
        document.paragraphs.append({"note", options.value("notes").toString()});
    }
    documents::ExportDocument validated;
    if (!documents::ExportDocument::fromVariant(document.toVariant(), &validated, error)) return {};
    QStringList preview;
    for (const auto& paragraph : validated.paragraphs) preview.append(paragraph.text);
    auto previewText = preview.join(QStringLiteral("\n\n"));
    if (fountain) {
        const auto converted = documents::formatFountain(validated);
        if (!converted.error.isEmpty()) { *error = converted.error; return {}; }
        previewText = converted.text;
        warnings.append(converted.warnings);
    }
    if (fdx) {
        const auto converted = documents::formatFdx(validated);
        if (!converted.error.isEmpty()) { *error = converted.error; return {}; }
        previewText = converted.preview;
        warnings.append(converted.warnings);
    }
    return {{"document", validated.toVariant()}, {"preview", previewText},
        {"fields", fields}, {"warnings", warnings}, {"selections", selections}};
}

} // 命名空间 sceneforge::project
