#include "aivideorequestsummary.h"

#include <QHash>
#include <QMetaType>
#include <QSet>
#include <QStringList>

namespace sceneforge::ai {
namespace {

QString contextFieldLabel(const QString& field)
{
    static const QHash<QString, QString> labels{
        {QStringLiteral("description"), QStringLiteral("描述")},
        {QStringLiteral("storySynopsis"), QStringLiteral("故事梗概")},
        {QStringLiteral("genre"), QStringLiteral("题材")},
        {QStringLiteral("theme"), QStringLiteral("主题")},
        {QStringLiteral("centralConflict"), QStringLiteral("核心冲突")},
        {QStringLiteral("characterRelationships"), QStringLiteral("人物关系")},
        {QStringLiteral("endingDirection"), QStringLiteral("结局方向")},
        {QStringLiteral("episodeOutline"), QStringLiteral("分集大纲")},
        {QStringLiteral("sceneOutline"), QStringLiteral("场次大纲")},
        {QStringLiteral("targetAudience"), QStringLiteral("目标受众")},
        {QStringLiteral("tone"), QStringLiteral("整体氛围")},
        {QStringLiteral("targetDuration"), QStringLiteral("目标时长")},
        {QStringLiteral("language"), QStringLiteral("创作语言")},
        {QStringLiteral("platformDirection"), QStringLiteral("平台方向")},
        {QStringLiteral("requiredElements"), QStringLiteral("必须包含")},
        {QStringLiteral("forbiddenElements"), QStringLiteral("避免内容")},
        {QStringLiteral("title"), QStringLiteral("标题")},
        {QStringLiteral("name"), QStringLiteral("名称")},
        {QStringLiteral("text"), QStringLiteral("剧本文本")},
        {QStringLiteral("paragraph"), QStringLiteral("段落内容")},
        {QStringLiteral("blockType"), QStringLiteral("段落类型")},
        {QStringLiteral("goal"), QStringLiteral("场次目标")},
        {QStringLiteral("conflictOrTurn"), QStringLiteral("冲突或转折")},
        {QStringLiteral("targetDurationSeconds"), QStringLiteral("目标时长（秒）")},
        {QStringLiteral("breakdown"), QStringLiteral("场次拆解")},
        {QStringLiteral("location"), QStringLiteral("地点")},
        {QStringLiteral("timeOfDay"), QStringLiteral("时间")},
        {QStringLiteral("setting"), QStringLiteral("环境")},
        {QStringLiteral("characters"), QStringLiteral("角色")},
        {QStringLiteral("props"), QStringLiteral("道具")},
        {QStringLiteral("actionSummary"), QStringLiteral("动作摘要")},
        {QStringLiteral("emotionalGoal"), QStringLiteral("情绪目标")},
        {QStringLiteral("visualToneException"), QStringLiteral("本场视觉基调例外")},
        {QStringLiteral("design"), QStringLiteral("镜头设计")},
        {QStringLiteral("shotSize"), QStringLiteral("景别")},
        {QStringLiteral("composition"), QStringLiteral("构图")},
        {QStringLiteral("durationSeconds"), QStringLiteral("时长（秒）")},
        {QStringLiteral("action"), QStringLiteral("动作")},
        {QStringLiteral("expression"), QStringLiteral("表情与姿态")},
        {QStringLiteral("framing"), QStringLiteral("景别与构图")},
        {QStringLiteral("cameraAngle"), QStringLiteral("机位")},
        {QStringLiteral("cameraMovement"), QStringLiteral("镜头运动")},
        {QStringLiteral("emotion"), QStringLiteral("情绪")},
        {QStringLiteral("pace"), QStringLiteral("节奏")},
        {QStringLiteral("visualStyle"), QStringLiteral("视觉风格")},
        {QStringLiteral("motionElements"), QStringLiteral("运动元素")},
        {QStringLiteral("stillElements"), QStringLiteral("静止元素")},
        {QStringLiteral("soundNotes"), QStringLiteral("声音备注")},
        {QStringLiteral("visualToneDeviation"), QStringLiteral("视觉基调偏离")},
        {QStringLiteral("visualToneDeviationReason"), QStringLiteral("偏离原因")},
        {QStringLiteral("itemType"), QStringLiteral("设定类别")},
        {QStringLiteral("type"), QStringLiteral("设定类别")},
        {QStringLiteral("appearance"), QStringLiteral("外观")},
        {QStringLiteral("costume"), QStringLiteral("常用服装")},
        {QStringLiteral("hairstyle"), QStringLiteral("发型")},
        {QStringLiteral("ageAppearance"), QStringLiteral("年龄感")},
        {QStringLiteral("bodyType"), QStringLiteral("体态")},
        {QStringLiteral("signatureFeatures"), QStringLiteral("标志特征")},
        {QStringLiteral("details"), QStringLiteral("补充设定")},
        {QStringLiteral("contentStatus"), QStringLiteral("确认状态")},
        {QStringLiteral("certaintyStatus"), QStringLiteral("确定程度")},
        {QStringLiteral("usage"), QStringLiteral("用途")},
        {QStringLiteral("corePromise"), QStringLiteral("核心承诺")},
        {QStringLiteral("intendedAudience"), QStringLiteral("目标观众")},
        {QStringLiteral("appeal"), QStringLiteral("吸引力")},
        {QStringLiteral("overallTone"), QStringLiteral("整体基调")},
        {QStringLiteral("rule"), QStringLiteral("规则")},
        {QStringLiteral("consequence"), QStringLiteral("后果")},
        {QStringLiteral("exceptions"), QStringLiteral("例外")},
        {QStringLiteral("timePeriod"), QStringLiteral("时代背景")},
        {QStringLiteral("socialContext"), QStringLiteral("社会背景")},
        {QStringLiteral("technologyLevel"), QStringLiteral("技术水平")},
        {QStringLiteral("identity"), QStringLiteral("身份")},
        {QStringLiteral("motivation"), QStringLiteral("动机")},
        {QStringLiteral("conflict"), QStringLiteral("冲突")},
        {QStringLiteral("experience"), QStringLiteral("经历")},
        {QStringLiteral("personality"), QStringLiteral("性格")},
        {QStringLiteral("speechStyle"), QStringLiteral("说话方式")},
        {QStringLiteral("relationships"), QStringLiteral("人物关系")},
        {QStringLiteral("growth"), QStringLiteral("成长")},
        {QStringLiteral("function"), QStringLiteral("作用")},
        {QStringLiteral("timeConditions"), QStringLiteral("时间条件")},
        {QStringLiteral("visualFeatures"), QStringLiteral("视觉特征")},
        {QStringLiteral("availableProps"), QStringLiteral("可用道具")},
        {QStringLiteral("limitations"), QStringLiteral("限制")},
        {QStringLiteral("parties"), QStringLiteral("关系双方")},
        {QStringLiteral("relationshipType"), QStringLiteral("关系类型")},
        {QStringLiteral("history"), QStringLiteral("关系历史")},
        {QStringLiteral("tension"), QStringLiteral("关系张力")},
        {QStringLiteral("change"), QStringLiteral("关系变化")},
        {QStringLiteral("owner"), QStringLiteral("持有者")},
        {QStringLiteral("constraints"), QStringLiteral("使用约束")},
        {QStringLiteral("palette"), QStringLiteral("配色")},
        {QStringLiteral("lighting"), QStringLiteral("光线")},
        {QStringLiteral("references"), QStringLiteral("参考说明")},
        {QStringLiteral("style"), QStringLiteral("风格")},
        {QStringLiteral("fact"), QStringLiteral("事实")},
        {QStringLiteral("scope"), QStringLiteral("适用范围")},
        {QStringLiteral("verification"), QStringLiteral("核验说明")},
        {QStringLiteral("relatedItems"), QStringLiteral("关联设定")}
    };
    return labels.value(field);
}

QString contextSourceTypeLabel(const QString& type)
{
    static const QHash<QString, QString> labels{
        {QStringLiteral("shots"), QStringLiteral("镜头")},
        {QStringLiteral("scenes"), QStringLiteral("场次")},
        {QStringLiteral("scriptBlocks"), QStringLiteral("剧本段落")},
        {QStringLiteral("bibleItems"), QStringLiteral("创作设定")},
        {QStringLiteral("projectBrief"), QStringLiteral("作品简报")},
        {QStringLiteral("episodeBrief"), QStringLiteral("剧集简报")}
    };
    return labels.value(type, QStringLiteral("作品资料"));
}

QString contextFieldValue(const QString& field, const QString& value)
{
    static const QHash<QString, QHash<QString, QString>> labels{
        {QStringLiteral("blockType"), {
            {QStringLiteral("unstructured_text"), QStringLiteral("自由文本")},
            {QStringLiteral("scene_heading"), QStringLiteral("场景标题")},
            {QStringLiteral("scene_description"), QStringLiteral("场景描述")},
            {QStringLiteral("action"), QStringLiteral("动作")},
            {QStringLiteral("character"), QStringLiteral("角色")},
            {QStringLiteral("dialogue"), QStringLiteral("对白")},
            {QStringLiteral("parenthetical"), QStringLiteral("括号提示")},
            {QStringLiteral("narration"), QStringLiteral("旁白")},
            {QStringLiteral("voice_over"), QStringLiteral("画外音")},
            {QStringLiteral("sound_effect"), QStringLiteral("音效")},
            {QStringLiteral("music"), QStringLiteral("音乐")},
            {QStringLiteral("transition"), QStringLiteral("转场")}
        }},
        {QStringLiteral("itemType"), {
            {QStringLiteral("project_position"), QStringLiteral("作品定位")},
            {QStringLiteral("story_rule"), QStringLiteral("世界规则")},
            {QStringLiteral("era"), QStringLiteral("时代背景")},
            {QStringLiteral("character"), QStringLiteral("角色")},
            {QStringLiteral("location"), QStringLiteral("地点")},
            {QStringLiteral("relationship"), QStringLiteral("人物关系")},
            {QStringLiteral("prop"), QStringLiteral("道具")},
            {QStringLiteral("visual_tone"), QStringLiteral("视觉基调")},
            {QStringLiteral("continuity_fact"), QStringLiteral("连续性事实")},
            {QStringLiteral("localization_term"), QStringLiteral("本地化词条")}
        }},
        {QStringLiteral("type"), {
            {QStringLiteral("project_position"), QStringLiteral("作品定位")},
            {QStringLiteral("story_rule"), QStringLiteral("世界规则")},
            {QStringLiteral("era"), QStringLiteral("时代背景")},
            {QStringLiteral("character"), QStringLiteral("角色")},
            {QStringLiteral("location"), QStringLiteral("地点")},
            {QStringLiteral("relationship"), QStringLiteral("人物关系")},
            {QStringLiteral("prop"), QStringLiteral("道具")},
            {QStringLiteral("visual_tone"), QStringLiteral("视觉基调")},
            {QStringLiteral("continuity_fact"), QStringLiteral("连续性事实")},
            {QStringLiteral("localization_term"), QStringLiteral("本地化词条")}
        }},
        {QStringLiteral("visualToneDeviation"), {
            {QStringLiteral("none"), QStringLiteral("未偏离")},
            {QStringLiteral("intentional"), QStringLiteral("有意偏离")}
        }},
        {QStringLiteral("contentStatus"), {
            {QStringLiteral("draft"), QStringLiteral("草稿")},
            {QStringLiteral("confirmed"), QStringLiteral("已确认")},
            {QStringLiteral("suggestion"), QStringLiteral("待审核建议")}
        }},
        {QStringLiteral("certaintyStatus"), {
            {QStringLiteral("confirmed"), QStringLiteral("已确认")},
            {QStringLiteral("provisional"), QStringLiteral("暂定")},
            {QStringLiteral("undecided"), QStringLiteral("待决定")},
            {QStringLiteral("immutable"), QStringLiteral("禁止改变")}
        }},
        {QStringLiteral("setting"), {
            {QStringLiteral("interior"), QStringLiteral("内景")},
            {QStringLiteral("exterior"), QStringLiteral("外景")},
            {QStringLiteral("mixed"), QStringLiteral("内外景结合")}
        }}
    };
    const auto found = labels.constFind(field);
    if (found == labels.cend()) return value;
    return found->value(value, QStringLiteral("未识别的选项"));
}

bool isContextEnumField(const QString& field)
{
    return field == QStringLiteral("blockType") || field == QStringLiteral("itemType")
        || field == QStringLiteral("type") || field == QStringLiteral("visualToneDeviation")
        || field == QStringLiteral("contentStatus") || field == QStringLiteral("certaintyStatus")
        || field == QStringLiteral("setting");
}

void appendContextValue(QStringList* lines, const QString& label,
                        const QVariant& value, int depth = 0,
                        const QString& enumField = {})
{
    if (lines == nullptr || depth > 8 || !value.isValid() || value.isNull()) return;
    const QString indentation(depth * 2, QLatin1Char(' '));
    if (value.metaType().id() == QMetaType::QVariantMap) {
        static const QSet<QString> internalFields{
            QStringLiteral("id"), QStringLiteral("projectId"), QStringLiteral("episodeId"),
            QStringLiteral("sceneId"), QStringLiteral("shotId"), QStringLiteral("sortOrder"),
            QStringLiteral("workflowStatus"), QStringLiteral("scriptBlockIds"),
            QStringLiteral("bibleItemIds"), QStringLiteral("designCandidates"),
            QStringLiteral("mediaAssets")
        };
        const QVariantMap fields = value.toMap();
        const qsizetype initialSize = lines->size();
        for (auto it = fields.cbegin(); it != fields.cend(); ++it) {
            if (internalFields.contains(it.key())) continue;
            const QString fieldLabel = contextFieldLabel(it.key());
            if (fieldLabel.isEmpty()) continue;
            appendContextValue(lines, fieldLabel, it.value(),
                               depth + (label.isEmpty() ? 0 : 1), it.key());
        }
        if (!label.isEmpty() && lines->size() > initialSize) {
            lines->insert(initialSize, indentation + label + QStringLiteral("："));
        }
        return;
    }
    if (value.metaType().id() == QMetaType::QVariantList) {
        const QVariantList values = value.toList();
        if (values.isEmpty()) return;
        if (!label.isEmpty()) lines->append(indentation + label + QStringLiteral("："));
        for (qsizetype index = 0; index < values.size(); ++index) {
            appendContextValue(lines, QStringLiteral("第 %1 项").arg(index + 1),
                               values.at(index), depth + 1, enumField);
        }
        return;
    }
    QString text = contextFieldValue(enumField, value.toString().trimmed());
    if (isContextEnumField(enumField)
        && text == QStringLiteral("未识别的选项")) return;
    if (text.isEmpty()) return;
    lines->append(indentation + (label.isEmpty() ? QString() : label + QStringLiteral("："))
                  + text);
}

QString rightsStatusLabel(const QString& status)
{
    static const QHash<QString, QString> labels{
        {QStringLiteral("owned"), QStringLiteral("自有/原创")},
        {QStringLiteral("licensed"), QStringLiteral("已获授权")},
        {QStringLiteral("authorized"), QStringLiteral("已确认授权")},
        {QStringLiteral("pending"), QStringLiteral("待确认")},
        {QStringLiteral("restricted"), QStringLiteral("存在限制")},
        {QStringLiteral("unusable"), QStringLiteral("禁止使用")},
        {QStringLiteral("unknown"), QStringLiteral("未知")}
    };
    return labels.value(status, status.isEmpty() ? QStringLiteral("未知") : status);
}

QString referenceAspectLabel(const QString& aspect)
{
    static const QHash<QString, QString> labels{
        {QStringLiteral("character"), QStringLiteral("角色")},
        {QStringLiteral("costume"), QStringLiteral("服装")},
        {QStringLiteral("action"), QStringLiteral("动作")},
        {QStringLiteral("expression"), QStringLiteral("表情")},
        {QStringLiteral("composition"), QStringLiteral("构图")},
        {QStringLiteral("camera"), QStringLiteral("镜头运动")},
        {QStringLiteral("environment"), QStringLiteral("环境")},
        {QStringLiteral("lighting"), QStringLiteral("光线")},
        {QStringLiteral("color"), QStringLiteral("色彩")},
        {QStringLiteral("style"), QStringLiteral("画风")}
    };
    return labels.value(aspect, aspect);
}

QString visualTypeLabel(const QString& type)
{
    static const QHash<QString, QString> labels{
        {QStringLiteral("live_action"), QStringLiteral("实拍感")},
        {QStringLiteral("animation_2d"), QStringLiteral("二维动画")},
        {QStringLiteral("animation_3d"), QStringLiteral("三维动画")},
        {QStringLiteral("dynamic_comic"), QStringLiteral("动态漫画")}
    };
    return labels.value(type, type);
}

} // namespace

QString buildAiVideoContextSummary(const QVariantList& sources)
{
    if (sources.isEmpty()) return QStringLiteral("无已选作品资料。");
    QStringList lines;
    for (const QVariant& value : sources) {
        const QVariantMap source = value.toMap();
        const QString sourceType = contextSourceTypeLabel(
            source.value(QStringLiteral("type")).toString());
        const QString title = source.value(QStringLiteral("title")).toString().trimmed();
        lines.append(QStringLiteral("%1%2")
            .arg(sourceType, title.isEmpty() ? QString() : QStringLiteral("：") + title));
        appendContextValue(&lines, {}, source.value(QStringLiteral("content")), 1);
    }
    return lines.join(QLatin1Char('\n'));
}

QString buildAiVideoRequestSummary(const AiVideoGenerationRequest& request)
{
    QStringList lines{
        QStringLiteral("用户确认的视频生成要求："), request.prompt.trimmed()};
    const auto add = [&lines](const QString& label, const QString& value) {
        if (!value.trimmed().isEmpty()) lines.append(label + QStringLiteral("：") + value.trimmed());
    };
    if (request.continuityIntent == QStringLiteral("intentional_change")) {
        lines.append(QStringLiteral("连续性意图：有意改变已确认设定"));
        add(QStringLiteral("有意变化说明"), request.continuityChangeNote);
    } else {
        lines.append(QStringLiteral("连续性意图：沿用已确认设定"));
    }
    add(QStringLiteral("不希望出现"), request.negativePrompt);
    add(QStringLiteral("保留内容"), request.preserveElements);
    add(QStringLiteral("避免内容"), request.avoidElements);
    add(QStringLiteral("优先参考"), request.preferredReferenceElements);
    add(QStringLiteral("主体"), request.subject);
    add(QStringLiteral("动作"), request.action);
    add(QStringLiteral("表情"), request.expression);
    add(QStringLiteral("环境"), request.environment);
    add(QStringLiteral("景别与构图"), request.framing);
    add(QStringLiteral("机位"), request.cameraAngle);
    add(QStringLiteral("镜头运动"), request.cameraMovement);
    add(QStringLiteral("情绪"), request.emotion);
    add(QStringLiteral("节奏"), request.pace);
    add(QStringLiteral("视觉风格"), request.visualStyle);
    add(QStringLiteral("需要运动的元素"), request.motionElements);
    add(QStringLiteral("保持静止的元素"), request.stillElements);
    if (!request.dynamicComicFrames.isEmpty()) {
        lines.append(QStringLiteral("动态漫画画格序列（按顺序）："));
        int frameNumber = 0;
        for (const QVariant& value : request.dynamicComicFrames) {
            const QVariantMap frame = value.toMap();
            lines.append(QStringLiteral("画格 %1 · %2 秒 · 参考画格：%3 · 运动：%4 · 静止：%5 · 台词：%6")
                .arg(++frameNumber)
                .arg(frame.value(QStringLiteral("durationSeconds")).toInt())
                .arg(frame.value(QStringLiteral("referenceAssetTitle")).toString().trimmed()
                         .isEmpty() ? QStringLiteral("未指定")
                                    : frame.value(QStringLiteral("referenceAssetTitle")).toString().trimmed())
                .arg(frame.value(QStringLiteral("motionElements")).toString().trimmed())
                .arg(frame.value(QStringLiteral("stillElements")).toString().trimmed())
                .arg(frame.value(QStringLiteral("dialogue")).toString().trimmed()));
        }
    }
    add(QStringLiteral("画幅"), request.aspectRatio);
    add(QStringLiteral("分辨率"), request.resolution);
    if (request.desiredDurationSeconds > 0) {
        add(QStringLiteral("目标时长（秒）"), QString::number(request.desiredDurationSeconds));
    }
    add(QStringLiteral("视觉类型"), visualTypeLabel(request.visualType));
    const QVariantList selectedContext = request.contextManifest
        .value(QStringLiteral("selectedContext")).toList();
    if (selectedContext.isEmpty()) {
        lines.append(QStringLiteral("所选作品资料：无"));
    } else {
        lines.append(QStringLiteral("本次选用的作品资料："));
        lines.append(buildAiVideoContextSummary(selectedContext));
    }
    const QVariantList references = request.contextManifest
        .value(QStringLiteral("references")).toList();
    if (references.isEmpty()) {
        lines.append(QStringLiteral("视觉参考素材：无"));
    } else {
        lines.append(QStringLiteral("本次选用的视觉参考素材："));
        for (const QVariant& value : references) {
            const QVariantMap reference = value.toMap();
            const QString mediaType = reference.value(QStringLiteral("mediaType")).toString();
            const QString mediaTypeLabel = mediaType == QStringLiteral("image")
                ? QStringLiteral("图片") : mediaType == QStringLiteral("video")
                    ? QStringLiteral("视频") : QStringLiteral("媒体");
            const QString title = reference.value(QStringLiteral("title")).toString().trimmed();
            lines.append(QStringLiteral("- %1（%2；权利状态：%3）")
                .arg(title.isEmpty() ? QStringLiteral("未命名参考") : title,
                     mediaTypeLabel,
                     rightsStatusLabel(reference.value(QStringLiteral("rightsStatus")).toString())));
            QStringList aspects;
            for (const QVariant& aspect : reference.value(QStringLiteral("partialReferenceAspects")).toList()) {
                aspects.append(referenceAspectLabel(aspect.toString()));
            }
            if (!aspects.isEmpty()) {
                lines.append(QStringLiteral("  仅复用画面要素：") + aspects.join(QStringLiteral("、")));
            }
            const QString guidance = reference.value(QStringLiteral("partialReferenceGuidance"))
                                         .toString().trimmed();
            if (!guidance.isEmpty()) lines.append(QStringLiteral("  局部参考说明：") + guidance);
        }
    }
    return lines.join(QLatin1Char('\n'));
}

} // namespace sceneforge::ai
