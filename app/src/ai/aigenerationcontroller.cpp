#include "aigenerationcontroller.h"

#include "aisettingscontroller.h"
#include "aiserviceprofile.h"
#include "../project/projectcontroller.h"
#include "../project/scriptcandidatecodec.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace sceneforge::ai {

AiGenerationController::AiGenerationController(
    project::ProjectController* projectController,
    AiSettingsController* settingsController,
    AiCredentialStore* credentialStore,
    QObject* parent)
    : QObject(parent),
      m_projectController(projectController),
      m_settingsController(settingsController),
      m_credentialStore(credentialStore)
{
    if (m_projectController) {
        connect(this, &AiGenerationController::stateChanged, m_projectController, [this] {
            m_projectController->setAiGenerationActive(this, busy());
        });
    }
    connect(&m_adapter, &AiTextServiceAdapter::candidatesReady,
            this, &AiGenerationController::onCompletion);
    connect(&m_adapter, &AiTextServiceAdapter::requestFailed,
            this, &AiGenerationController::onFailure);
}

QString AiGenerationController::preparedTaskId() const
{
    return m_preparedTaskId;
}

bool AiGenerationController::busy() const
{
    return !m_networkTasks.isEmpty();
}

QString AiGenerationController::errorMessage() const
{
    return m_errorMessage;
}

QString AiGenerationController::statusMessage() const
{
    return m_statusMessage;
}

QString AiGenerationController::prepareTask(const QString& operation,
                                           const QString& targetType,
                                           const QString& targetId,
                                           const QString& profileId,
                                           bool includeBrief,
                                           bool includeBible,
                                           bool includeScript,
                                           const QString& additionalInstruction,
                                           int candidateCount,
                                           const QString& additionalContext)
{
    const bool scriptRewriteOperation = operation == QStringLiteral("script_rewrite")
        || operation == QStringLiteral("script_compress")
        || operation == QStringLiteral("script_expand")
        || operation == QStringLiteral("script_polish")
        || operation == QStringLiteral("script_style_adjust");
    const bool supportsMultipleCandidates = operation == QStringLiteral("script_generate")
                                            || scriptRewriteOperation
                                            || operation == QStringLiteral("bible_update_suggest");
    const bool storyboardOperation = operation == QStringLiteral("storyboard_generate");
    if (!supportsMultipleCandidates) {
        candidateCount = 1;
    } else if (candidateCount != 1 && candidateCount != 3) {
        setError(QStringLiteral("候选数量只支持 1 或 3。"));
        return {};
    }
    if (m_projectController == nullptr || m_settingsController == nullptr) {
        setError(QStringLiteral("AI 生成所需的作品或服务设置不可用。"));
        return {};
    }
    const QVariantMap profileValues = findProfile(profileId);
    if (profileValues.isEmpty()
        || profileValues.value(QStringLiteral("capability")).toString()
               != QStringLiteral("text")) {
        setError(QStringLiteral("请选择已配置的文本生成服务。"));
        return {};
    }
    const AiServiceProfile profile = AiServiceProfile::fromVariantMap(profileValues);
    QString profileError;
    if (!profile.isValid(&profileError)) {
        setError(profileError);
        return {};
    }
    if (!m_credentialStore || !m_credentialStore->contains(profile.id)) {
        setError(QStringLiteral("所选文本服务尚未配置凭据。"));
        return {};
    }
    if (!profile.usesLoopbackEndpoint()
        && !m_settingsController->isServiceAuthorized(profile.id)) {
        setError(QStringLiteral("所选外部服务尚未授权；请先在 AI 服务设置中查看数据处理说明并授权。"));
        return {};
    }

    const QVariantMap context = m_projectController->aiContextSnapshot(
        targetType, targetId, includeBrief, includeBible, includeScript);
    if (!context.value(QStringLiteral("valid")).toBool()) {
        setError(context.value(QStringLiteral("error")).toString());
        return {};
    }
    QVariantMap storyboardTarget;
    QJsonObject storyboardBaseline;
    if (storyboardOperation) {
        storyboardTarget = m_projectController->aiStoryboardTargetSnapshot(targetType, targetId);
        if (!storyboardTarget.value(QStringLiteral("valid")).toBool()) {
            setError(storyboardTarget.value(QStringLiteral("error")).toString());
            return {};
        }
        storyboardBaseline = QJsonDocument::fromJson(
            storyboardTarget.value(QStringLiteral("targetSnapshotJson")).toString().toUtf8()).object();
    }
    QString continuationEpisodeId;
    QString continuationEpisodeTitle;
    QString continuationScriptSha256;
    QString continuationContextSha256;
    QString continuationTargetSha256;
    if (operation == QStringLiteral("script_continue")) {
        if (!includeScript) {
            setError(QStringLiteral("剧本续写需要包含目标范围内的剧本正文。"));
            return {};
        }
        continuationContextSha256 = QString::fromLatin1(QCryptographicHash::hash(
            context.value(QStringLiteral("contextText")).toString().toUtf8(),
            QCryptographicHash::Sha256).toHex());
        const QJsonObject contextManifest = QJsonDocument::fromJson(
            context.value(QStringLiteral("contextManifestJson")).toString().toUtf8()).object();
        if (targetType == QStringLiteral("project")) {
            const QVariantList projectEpisodes = m_projectController->episodes();
            if (projectEpisodes.isEmpty()) {
                setError(QStringLiteral("全剧没有可续写的剧集。"));
                return {};
            }
            const QVariantMap lastEpisode = projectEpisodes.last().toMap();
            continuationEpisodeId = lastEpisode.value(QStringLiteral("id")).toString();
            continuationEpisodeTitle = lastEpisode.value(QStringLiteral("title")).toString();
            const QByteArray serializedScriptBlocks = QJsonDocument(
                contextManifest.value(QStringLiteral("targetScriptBlocks")).toArray())
                                                           .toJson(QJsonDocument::Compact);
            continuationScriptSha256 = QString::fromLatin1(QCryptographicHash::hash(
                serializedScriptBlocks, QCryptographicHash::Sha256).toHex());
        } else if (targetType == QStringLiteral("script_block")) {
            continuationTargetSha256 = contextManifest.value(
                QStringLiteral("targetContentSha256")).toString();
        } else {
            const QByteArray serializedScriptBlocks = QJsonDocument(
                contextManifest.value(QStringLiteral("targetScriptBlocks")).toArray())
                                                           .toJson(QJsonDocument::Compact);
            continuationTargetSha256 = QString::fromLatin1(QCryptographicHash::hash(
                serializedScriptBlocks, QCryptographicHash::Sha256).toHex());
        }
    }
    if (scriptRewriteOperation && targetType != QStringLiteral("script_block")
        && !includeScript) {
        setError(QStringLiteral("批量改写必须包含目标剧本正文；请在发送上下文中保留剧本内容。"));
        return {};
    }
    const QString contextTargetTitle = context.value(QStringLiteral("targetTitle")).toString();
    const QString targetTitle = operation == QStringLiteral("script_continue")
            && targetType == QStringLiteral("project")
        ? QStringLiteral("全剧末尾续写：") + contextTargetTitle
        : contextTargetTitle;
    QString systemInstruction;
    QString operationLabel;
    if (operation == QStringLiteral("story_development")) {
        operationLabel = QStringLiteral("故事发展建议");
        systemInstruction = QStringLiteral(
            "你是短剧故事顾问。只依据用户提供的创作上下文和要求工作；把不确定信息保留为建议，不得把推测写成已确认事实。"
            "只返回一个 JSON 对象，键仅使用 theme、storySynopsis、centralConflict、characterRelationships、endingDirection、episodeOutline、sceneOutline，值必须是字符串。"
            "只填入本次确实有用的字段，未涉及字段返回空字符串，不要附加 Markdown 代码围栏或解释。");
    } else if (operation == QStringLiteral("bible_suggest")) {
        operationLabel = QStringLiteral("创作圣经设定建议");
        systemInstruction = QStringLiteral(
            "你是短剧创作顾问。只根据用户明确提供的创意和上下文提出创作圣经候选；"
            "未知内容不得伪装为事实，所有条目的 certaintyStatus 必须为 provisional 或 undecided。"
            "只返回一个 JSON 对象，格式为 {\"items\":[{\"type\":\"character|location|story_rule|era|relationship|prop|project_position|visual_tone|continuity_fact|localization_term\","
            "\"name\":\"名称\",\"description\":\"简要说明\",\"certaintyStatus\":\"provisional\","
            "\"details\":{}}]}。details 只能包含与 type 对应的已知字符串字段；不确定或不相关的字段省略。"
            "不要将候选表述为已确认设定，不附加 Markdown 或解释。");
    } else if (operation == QStringLiteral("bible_update_suggest")) {
        operationLabel = QStringLiteral("既有创作圣经修改建议");
        systemInstruction = QStringLiteral(
            "你是短剧设定顾问。只根据用户提供的既有条目和上下文提出修改建议，不能把推测写成事实；"
            "只修改用户要求涉及的字段，未要求修改的字段不要返回，不能更改设定类型或确定性状态。"
            "每次生成只返回一个独立方案；只返回一个 JSON 对象，格式为 {\"items\":[{\"name\":\"建议的新名称\","
            "\"description\":\"建议的新说明\","
            "\"details\":{\"对应类型的字段\":\"建议值\"}}]}。"
            "只在确有修改建议时返回字段；details 只能使用目标类型允许的字符串字段。"
            "不得将建议表述为已确认设定，不附加 Markdown 或解释。");
    } else if (operation == QStringLiteral("script_generate")) {
        operationLabel = QStringLiteral("剧本草稿生成");
        if (targetType == QStringLiteral("project")) {
            systemInstruction = QStringLiteral(
                "你是短剧编剧。依据用户提供的全剧上下文，为列表中的每一集分别生成完整剧本草稿；"
                "遵守既有集身份和明确设定，不增删或重命名剧集，不补造为确定事实的缺失信息。"
                "只返回一个 JSON 对象，格式为 {\"format\":\"sceneforge.project-script.v1\","
                "\"episodes\":[{\"episodeId\":\"清单中的稳定剧集 ID\","
                "\"title\":\"清单中的剧集标题\",\"text\":\"该集完整剧本正文\"}]}。"
                "episodes 必须按清单顺序逐集返回且每集恰好一次；不可更改 episodeId 或 title。"
                "不要附加 Markdown、解释或清单外的集。候选确认前不得声称已写入正式剧本。");
        } else {
            systemInstruction = QStringLiteral(
                "你是短剧编剧。只依据用户提供的创作上下文和要求撰写剧本草稿；遵守其中明确设定，不补造为确定事实的缺失信息。"
                "只返回剧本正文，不要解释写作过程或声称内容已确认。");
        }
    } else if (operation == QStringLiteral("script_continue")) {
        operationLabel = QStringLiteral("剧本续写");
        systemInstruction = QStringLiteral(
            "你是短剧编剧。依据用户提供的上下文续写剧本，保持人物说话方式、因果和场景连续性。"
            "只返回续写的剧本正文，不重复原文，不要解释写作过程。");
        if (targetType == QStringLiteral("project")) {
            systemInstruction += QStringLiteral(
                "本次目标为全剧末尾：结合全部剧集内容，从最后一集现有剧本结尾之后继续；"
                "不要改写、重复或重排已有剧集内容，也不要新建或重命名剧集。");
        }
    } else if (operation == QStringLiteral("script_rewrite")) {
        operationLabel = QStringLiteral("剧本改写");
        systemInstruction = QStringLiteral(
            "你是短剧编剧。按用户要求改写指定剧本段落，保留未要求改变的事实和设定。"
            "只返回可替换该段落的剧本文字，不要解释写作过程。");
    } else if (operation == QStringLiteral("script_compress")) {
        operationLabel = QStringLiteral("剧本压缩");
        systemInstruction = QStringLiteral(
            "你是短剧编剧。压缩指定剧本段落，保留关键因果、人物目标、冲突、角色说话方式和必要设定；"
            "删减重复表达，不得改变事件结果或补造事实。只返回可替换该段落的文本。");
    } else if (operation == QStringLiteral("script_expand")) {
        operationLabel = QStringLiteral("剧本扩写");
        systemInstruction = QStringLiteral(
            "你是短剧编剧。依据用户的具体要求扩写指定剧本段落，补充可表演的动作、反应或对白，"
            "保持已有因果、人物目标和设定，不得把未知内容写成已确认事实。只返回可替换该段落的文本。");
    } else if (operation == QStringLiteral("script_polish")) {
        operationLabel = QStringLiteral("剧本润色");
        systemInstruction = QStringLiteral(
            "你是短剧编剧。润色指定剧本段落的表达、节奏和可视化程度，保留原有情节事实、人物目标、"
            "冲突和角色说话方式。只返回可替换该段落的文本。");
    } else if (operation == QStringLiteral("script_style_adjust")) {
        operationLabel = QStringLiteral("剧本风格调整");
        systemInstruction = QStringLiteral(
            "你是短剧编剧。根据用户给出的风格方向调整指定剧本段落的语言和表达方式，"
            "不得改变未要求修改的剧情事实、人物目标、冲突和设定。只返回可替换该段落的文本。");
    } else if (operation == QStringLiteral("script_analysis")) {
        operationLabel = QStringLiteral("剧本分析与建议");
        systemInstruction = QStringLiteral(
            "你是短剧剧本顾问。分析用户提供的剧本和上下文，给出可定位的发现、理由和建议。"
            "应尽可能检查题材与主题（theme）、人物目标（character_goal）、核心冲突（conflict）、"
            "节奏（pacing）和目标时长（target_duration）五个创作维度；仅对上下文确有依据的维度提出具体、可执行的建议，"
            "目标时长未提供时不得编造目标或精确估算，可提示用户补充时长约束。也可报告连续性（continuity）或其他（other）问题。"
            "只返回一个 JSON 对象，格式为 {\"format\":\"sceneforge.script-analysis.v1\","
            "\"findings\":[{\"sourceId\":\"清单中的剧本段落 ID\","
            "\"quote\":\"来源中的原文片段\",\"category\":\"theme|character_goal|conflict|pacing|target_duration|continuity|other\","
            "\"severity\":\"low|medium|high\",\"observation\":\"发现\","
            "\"reason\":\"原因\",\"suggestion\":\"建议\"}]}。"
            "sourceId 必须逐字来自用户提供的可引用段落清单，quote 必须是对应原文中的连续片段；"
            "无法定位到清单内容时不要编造 ID，findings 返回空数组。"
            "不要重写或替换剧本，正式内容不会因分析结果自动改变；不要把推断表述成事实。"
            "不要附加 Markdown 代码围栏或解释。");
    } else if (storyboardOperation) {
        operationLabel = QStringLiteral("AI 分镜草案");
        systemInstruction = QStringLiteral(
            "你是短剧分镜师。只依据用户提供的剧本、场次、创作圣经和要求提出镜头草案。"
            "严格遵循给定的场次身份，不新增场次或来源段落；用可拍摄/可生成的主体、动作和构图描述镜头。"
            "目标若为单镜头，则只重写该稳定镜头身份；其他目标只提出新镜头，不覆盖现有镜头。"
            "每条镜头必须带上 sourceBlockIds 中实际支撑该镜头的剧本段落 ID；无法确认来源时返回空数组。"
            "景别、构图、机位、运动、主体、动作、情绪、声音提示可以为空字符串；预计时长为非负秒数，未知填 0。"
            "只返回一个 JSON 对象，格式为 {\"format\":\"sceneforge.storyboard-candidates.v1\","
            "\"shots\":[{\"sceneId\":\"清单中的场次 ID；无场次时为空字符串\","
            "\"targetShotId\":\"单镜头重写时填写目标镜头 ID，否则为空字符串\","
            "\"title\":\"简短镜头名称\",\"description\":\"完整画面描述\","
            "\"design\":{\"shotSize\":\"景别\",\"composition\":\"构图\","
            "\"cameraAngle\":\"机位\",\"cameraMovement\":\"镜头运动\","
            "\"subject\":\"画面主体\",\"action\":\"可见动作\","
            "\"emotion\":\"情绪\",\"soundNotes\":\"声音提示\","
            "\"durationSeconds\":0},\"sourceBlockIds\":[\"来源段落 ID\"],"
            "\"selected\":false}]}。shots 按呈现顺序排列，最多 50 条；单镜头目标必须恰好返回一条。"
            "候选只供用户逐镜头审核，selected 必须全部为 false；不得声称已写入正式分镜。"
            "不得附加 Markdown 代码围栏或解释。");
    } else {
        setError(QStringLiteral("所选 AI 创作操作暂不支持。"));
        return {};
    }

    if (operation == QStringLiteral("script_generate")
        && targetType == QStringLiteral("scene")) {
        systemInstruction += QStringLiteral(
            "本次目标是新场次。只使用已提供的创作圣经和简报；确保用户可在候选中核对角色目标、"
            "人物冲突、角色说话方式和地点规则。未提供或不确定的设定不得补造成既定事实。");
    }
    if (scriptRewriteOperation && targetType != QStringLiteral("script_block")) {
        systemInstruction += QStringLiteral(
            "本次目标包含多个稳定身份的剧本段落。逐段执行上述操作，只修改每段正文，不得增删段落、"
            "改变段落顺序、身份、场次关联或段落类型。只返回 JSON 对象，格式为 "
            "{\"format\":\"sceneforge.script-block-rewrites.v1\","
            "\"blocks\":[{\"blockId\":\"目标清单中的稳定段落 ID\","
            "\"text\":\"该段落改写后的完整正文\"}]}。blocks 必须按目标清单的顺序逐项返回，"
            "每个目标 ID 恰好一次，不能包含清单外的 ID；保留未要求改变的事实和设定。"
            "不得附加 Markdown 围栏或解释。");
    }

    QStringList requestParts;
    QJsonObject manifest = QJsonDocument::fromJson(
        context.value(QStringLiteral("contextManifestJson")).toString().toUtf8()).object();
    requestParts.append(QStringLiteral("创作目标：%1（%2）")
                            .arg(operationLabel, targetTitle));
    const QString contextText = context.value(QStringLiteral("contextText")).toString();
    requestParts.append(QStringLiteral("用户选择并可编辑的上下文：\n%1")
                            .arg(contextText.isEmpty()
                                     ? QStringLiteral("（未选择作品资料；请只使用下方本次要求。）")
                                     : contextText));
    if (storyboardOperation) {
        if (!includeScript) {
            storyboardBaseline.insert(QStringLiteral("scriptBlocks"), QJsonArray{});
        }
        if (!includeBrief) {
            storyboardBaseline.insert(QStringLiteral("projectBrief"), QJsonObject{});
            storyboardBaseline.insert(QStringLiteral("episodeBrief"), QJsonObject{});
        }
        if (!includeBible) storyboardBaseline.insert(QStringLiteral("bibleItems"), QJsonArray{});
        requestParts.append(QStringLiteral("固定分镜目标快照（含目标身份、场次、剧本来源、既有镜头和关联设定）：\n%1")
            .arg(QString::fromUtf8(QJsonDocument(storyboardBaseline)
                                      .toJson(QJsonDocument::Compact))));
        requestParts.append(QStringLiteral("目标场次摘要：\n%1")
            .arg(storyboardTarget.value(QStringLiteral("contextText")).toString().isEmpty()
                     ? QStringLiteral("（无已整理场次）")
                     : storyboardTarget.value(QStringLiteral("contextText")).toString()));
        requestParts.append(QStringLiteral("本次可使用的稳定身份清单：\n场次 ID：%1\n剧本段落 ID：%2\n既有镜头 ID：%3")
            .arg(QString::fromUtf8(QJsonDocument(QJsonArray::fromVariantList(
                     storyboardTarget.value(QStringLiteral("sceneIds")).toList()))
                     .toJson(QJsonDocument::Compact)),
                 QString::fromUtf8(QJsonDocument(QJsonArray::fromVariantList(
                     includeScript ? storyboardTarget.value(QStringLiteral("sourceBlockIds")).toList()
                                   : QVariantList{}))
                     .toJson(QJsonDocument::Compact)),
                 QString::fromUtf8(QJsonDocument(QJsonArray::fromVariantList(
                     storyboardTarget.value(QStringLiteral("existingShotIds")).toList()))
                     .toJson(QJsonDocument::Compact))));
    }
    if (operation == QStringLiteral("script_generate")
        && targetType == QStringLiteral("project")) {
        QJsonArray targetEpisodes;
        QStringList episodeLines;
        const QVariantList episodes = m_projectController->episodes();
        for (const QVariant& value : episodes) {
            const QVariantMap episode = value.toMap();
            const QString episodeId = episode.value(QStringLiteral("id")).toString();
            const QString episodeTitle = episode.value(QStringLiteral("title")).toString();
            targetEpisodes.append(QJsonObject{
                {QStringLiteral("episodeId"), episodeId},
                {QStringLiteral("title"), episodeTitle}
            });
            episodeLines.append(QStringLiteral("- episodeId: %1；标题：%2")
                                    .arg(episodeId, episodeTitle));
        }
        manifest.insert(QStringLiteral("targetEpisodes"), targetEpisodes);
        requestParts.append(QStringLiteral("全剧生成的剧集清单（身份及顺序固定）：\n%1")
                                .arg(episodeLines.join(QLatin1Char('\n'))));
    }
    if (scriptRewriteOperation && targetType != QStringLiteral("script_block")) {
        QStringList targetLines;
        const QJsonArray targets = manifest.value(QStringLiteral("targetScriptBlocks")).toArray();
        for (const QJsonValue& value : targets) {
            const QJsonObject target = value.toObject();
            QString location = target.value(QStringLiteral("episodeTitle")).toString();
            const QString sceneTitle = target.value(QStringLiteral("sceneTitle")).toString();
            if (!sceneTitle.isEmpty()) {
                location += QStringLiteral(" · ") + sceneTitle;
            }
            location += QStringLiteral(" · ")
                        + target.value(QStringLiteral("blockType")).toString();
            targetLines.append(QStringLiteral("- blockId: %1；位置：%2")
                                   .arg(target.value(QStringLiteral("blockId")).toString(),
                                        location));
        }
        if (targets.isEmpty()) {
            setError(QStringLiteral("批量改写目标中没有非空剧本段落。"));
            return {};
        }
        requestParts.append(QStringLiteral("批量改写目标段落清单（身份、顺序和范围固定）：\n%1")
                                .arg(targetLines.join(QLatin1Char('\n'))));
    }
    if (operation == QStringLiteral("script_analysis")) {
        QStringList sourceLines;
        const QJsonArray sources = manifest.value(QStringLiteral("sources")).toArray();
        for (const QJsonValue& value : sources) {
            const QJsonObject source = value.toObject();
            if (source.value(QStringLiteral("type")).toString()
                != QStringLiteral("script_block")) {
                continue;
            }
            sourceLines.append(QStringLiteral("- ID: %1；位置：%2")
                                   .arg(source.value(QStringLiteral("id")).toString(),
                                        source.value(QStringLiteral("title")).toString()));
        }
        requestParts.append(QStringLiteral("可引用剧本段落清单：\n%1")
                                .arg(sourceLines.isEmpty()
                                         ? QStringLiteral("（无可定位剧本段落）")
                                         : sourceLines.join(QLatin1Char('\n'))));
    }
    const QString normalizedContext = additionalContext.trimmed();
    if (!normalizedContext.isEmpty()) {
        requestParts.append(QStringLiteral("用户补充上下文：\n") + normalizedContext);
    }
    const QString normalizedInstruction = additionalInstruction.trimmed();
    if (!normalizedInstruction.isEmpty()) {
        requestParts.append(QStringLiteral("本次创作要求：\n") + normalizedInstruction);
    }
    QString requestText = requestParts.join(QStringLiteral("\n\n"));
    if (requestText.size() > 1000000) {
        setError(QStringLiteral("所选上下文过长；请减少上下文或拆分任务。"));
        return {};
    }

    manifest.insert(QStringLiteral("operation"), operation);
    manifest.insert(QStringLiteral("candidateCount"), candidateCount);
    if (storyboardOperation) {
        manifest.insert(QStringLiteral("storyboardEpisodeId"),
                        storyboardTarget.value(QStringLiteral("episodeId")).toString());
        manifest.insert(QStringLiteral("storyboardSceneIds"),
                        QJsonArray::fromVariantList(storyboardTarget.value(
                            QStringLiteral("sceneIds")).toList()));
        manifest.insert(QStringLiteral("storyboardSourceBlockIds"),
                        includeScript ? QJsonArray::fromVariantList(storyboardTarget.value(
                            QStringLiteral("sourceBlockIds")).toList()) : QJsonArray{});
        manifest.insert(QStringLiteral("storyboardExistingShotIds"),
                        QJsonArray::fromVariantList(storyboardTarget.value(
                            QStringLiteral("existingShotIds")).toList()));
        manifest.insert(QStringLiteral("storyboardTargetSnapshotSha256"),
                        storyboardTarget.value(QStringLiteral("targetSnapshotSha256")).toString());
        manifest.insert(QStringLiteral("storyboardTargetType"), targetType);
        manifest.insert(QStringLiteral("storyboardTargetId"), targetId);
        manifest.insert(QStringLiteral("storyboardTargetTitle"),
                        storyboardTarget.value(QStringLiteral("targetTitle")).toString());
        manifest.insert(QStringLiteral("storyboardTargetSceneId"),
                        storyboardTarget.value(QStringLiteral("sceneId")).toString());
    }
    if (operation == QStringLiteral("script_continue")) {
        manifest.insert(QStringLiteral("continuationContextSha256"),
                        continuationContextSha256);
        manifest.insert(QStringLiteral("continuationIncludeBrief"), includeBrief);
        manifest.insert(QStringLiteral("continuationIncludeBible"), includeBible);
    }
    if (!continuationEpisodeId.isEmpty()) {
        manifest.insert(QStringLiteral("continuationEpisodeId"), continuationEpisodeId);
        manifest.insert(QStringLiteral("continuationEpisodeTitle"), continuationEpisodeTitle);
        manifest.insert(QStringLiteral("continuationScriptSha256"), continuationScriptSha256);
    } else if (operation == QStringLiteral("script_continue")) {
        manifest.insert(QStringLiteral("continuationTargetSha256"),
                        continuationTargetSha256);
    }
    if (operation == QStringLiteral("script_analysis")) {
        manifest.insert(QStringLiteral("analysisCategoryVersion"), 1);
    }
    if (!normalizedContext.isEmpty()) {
        QJsonArray sources = manifest.value(QStringLiteral("sources")).toArray();
        sources.append(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("user_supplied_context")},
            {QStringLiteral("id"), QStringLiteral("manual")},
            {QStringLiteral("title"), QStringLiteral("用户补充上下文")},
            {QStringLiteral("characters"), normalizedContext.size()}
        });
        manifest.insert(QStringLiteral("sources"), sources);
    }
    manifest.insert(QStringLiteral("dataHandlingNote"),
                    profile.disclosureSummary());
    manifest.insert(QStringLiteral("serviceDisclosure"), QJsonObject::fromVariantMap(profile.disclosure));
    manifest.insert(QStringLiteral("serviceFingerprint"),
                    profile.authorizationFingerprint());
    manifest.insert(QStringLiteral("networkScope"), profile.usesLoopbackEndpoint()
                         ? QStringLiteral("local") : QStringLiteral("external"));

    const QVariantMap taskValues{
        {QStringLiteral("operation"), operation},
        {QStringLiteral("targetType"), targetType},
        {QStringLiteral("targetId"), targetId},
        {QStringLiteral("targetTitle"), targetTitle},
        {QStringLiteral("serviceId"), profile.id},
        {QStringLiteral("serviceName"), profile.name},
        {QStringLiteral("endpoint"), profile.endpoint},
        {QStringLiteral("model"), profile.model},
        {QStringLiteral("contextManifestJson"), QString::fromUtf8(
             QJsonDocument(manifest).toJson(QJsonDocument::Compact))},
        {QStringLiteral("systemInstruction"), systemInstruction},
        {QStringLiteral("requestText"), requestText}
    };
    const QString taskId = m_projectController->prepareAiTask(taskValues);
    if (taskId.isEmpty()) {
        setError(m_projectController->errorMessage());
        return {};
    }
    m_preparedTaskId = taskId;
    setStatus(QStringLiteral("请求预览已保存；尚未向服务发送内容。"));
    setError({});
    emit stateChanged();
    return taskId;
}

bool AiGenerationController::updatePreparedRequest(const QString& taskId,
                                                  const QString& systemInstruction,
                                                  const QString& requestText)
{
    if (m_projectController == nullptr
        || !m_projectController->updateAiTaskRequest(taskId, systemInstruction, requestText)) {
        setError(m_projectController != nullptr ? m_projectController->errorMessage()
                                                : QStringLiteral("作品控制器不可用。"));
        return false;
    }
    setError({});
    setStatus(QStringLiteral("发送内容已更新并保存。"));
    return true;
}

bool AiGenerationController::submitPreparedTask(const QString& taskId)
{
    if (m_projectController == nullptr || m_settingsController == nullptr
        || m_credentialStore == nullptr) {
        setError(QStringLiteral("AI 生成所需的作品、服务设置或凭据库不可用。"));
        return false;
    }
    const QVariantMap task = m_projectController->aiTask(taskId);
    if (task.value(QStringLiteral("status")).toString()
        != QStringLiteral("awaiting_confirmation")) {
        setError(QStringLiteral("任务不再等待发送确认。"));
        return false;
    }
    const QString profileId = task.value(QStringLiteral("serviceId")).toString();
    const QVariantMap profileValues = findProfile(profileId);
    if (profileValues.isEmpty()) {
        setError(QStringLiteral("任务所用服务配置已删除。请重新准备任务并选择服务。"));
        return false;
    }
    const AiServiceProfile profile = AiServiceProfile::fromVariantMap(profileValues);
    if (profile.capability != QStringLiteral("text")
        || profile.endpoint != task.value(QStringLiteral("endpoint")).toString()
        || profile.name != task.value(QStringLiteral("serviceName")).toString()
        || profile.model != task.value(QStringLiteral("model")).toString()) {
        setError(QStringLiteral("服务地址、名称或模型已变化；请重新查看发送范围后再试。"));
        return false;
    }
    const QJsonObject manifest = QJsonDocument::fromJson(
        task.value(QStringLiteral("contextManifestJson")).toString().toUtf8()).object();
    if (manifest.value(QStringLiteral("serviceFingerprint")).toString()
        != profile.authorizationFingerprint()) {
        setError(QStringLiteral("服务的数据处理说明或协议配置已变化；请重新查看服务信息和发送范围。"));
        return false;
    }
    if (!profile.usesLoopbackEndpoint()
        && !m_settingsController->isServiceAuthorized(profileId)) {
        setError(QStringLiteral("服务授权已撤销或失效，当前请求未发送。"));
        return false;
    }
    QString secret;
    QString credentialError;
    if (!m_credentialStore->retrieve(profileId, &secret, &credentialError)) {
        setError(credentialError);
        return false;
    }

    if (!m_projectController->setAiTaskRunning(taskId)) {
        setError(m_projectController->errorMessage());
        return false;
    }
    QString adapterError;
    const QString networkTaskId = m_adapter.submit(
        profile, secret,
        task.value(QStringLiteral("systemInstruction")).toString(),
        task.value(QStringLiteral("requestText")).toString(),
        task.value(QStringLiteral("operation")).toString() == QStringLiteral("story_development")
            || task.value(QStringLiteral("operation")).toString()
                   == QStringLiteral("bible_suggest")
            || task.value(QStringLiteral("operation")).toString()
                   == QStringLiteral("bible_update_suggest")
            || (task.value(QStringLiteral("operation")).toString()
                    == QStringLiteral("script_generate")
                && task.value(QStringLiteral("targetType")).toString()
                       == QStringLiteral("project")),
        manifest.value(QStringLiteral("candidateCount")).toInt(1),
        &adapterError);
    secret.fill(QChar(u'\0'));
    if (networkTaskId.isEmpty()) {
        m_projectController->failAiTask(taskId, QStringLiteral("invalid_request"), adapterError);
        setError(adapterError);
        return false;
    }
    m_networkTasks.insert(networkTaskId, taskId);
    m_preparedTaskId = taskId;
    setError({});
    setStatus(QStringLiteral("已发送；等待服务返回候选。"));
    emit stateChanged();
    return true;
}

bool AiGenerationController::cancelTask(const QString& taskId)
{
    if (m_projectController == nullptr) {
        setError(QStringLiteral("作品控制器不可用。"));
        return false;
    }
    const QVariantMap task = m_projectController->aiTask(taskId);
    const QString status = task.value(QStringLiteral("status")).toString();
    bool networkCancelled = false;
    if (status == QStringLiteral("running")) {
        for (auto found = m_networkTasks.cbegin(); found != m_networkTasks.cend(); ++found) {
            if (found.value() == taskId) {
                networkCancelled = m_adapter.cancel(found.key());
                break;
            }
        }

        // 某些网络后端在 abort() 时会同步发出失败信号，失败处理器可能已持久化取消状态。
        // 此时避免重复取消把已成功的用户操作报告为失败。
        if (m_projectController->aiTask(taskId).value(QStringLiteral("status")).toString()
            == QStringLiteral("cancelled")) {
            setError({});
            setStatus(QStringLiteral("已请求取消；远端是否停止处理无法确认。"));
            return true;
        }
    }
    if (!m_projectController->cancelAiTask(taskId)) {
        setError(m_projectController->errorMessage());
        return false;
    }
    setError({});
    setStatus(networkCancelled
                  ? QStringLiteral("已请求取消；服务端是否收到请求或停止处理无法确认。")
                  : QStringLiteral("已取消，未发送请求。"));
    return true;
}

QString AiGenerationController::prepareRetry(const QString& taskId)
{
    if (m_projectController == nullptr) {
        setError(QStringLiteral("作品控制器不可用。"));
        return {};
    }
    const QVariantMap task = m_projectController->aiTask(taskId);
    const QString status = task.value(QStringLiteral("status")).toString();
    if (task.isEmpty() || (status != QStringLiteral("failed")
                           && status != QStringLiteral("cancelled")
                           && status != QStringLiteral("interrupted"))) {
        setError(QStringLiteral("只有失败、取消或中断任务可以重新尝试。"));
        return {};
    }
    QVariantMap retry = task;
    retry.remove(QStringLiteral("id"));
    retry.insert(QStringLiteral("status"), QStringLiteral("awaiting_confirmation"));
    retry.insert(QStringLiteral("candidateText"), QString());
    retry.insert(QStringLiteral("errorCategory"), QString());
    retry.insert(QStringLiteral("errorMessage"), QString());
    const QString newTaskId = m_projectController->prepareAiTask(retry);
    if (newTaskId.isEmpty()) {
        setError(m_projectController->errorMessage());
        return {};
    }
    m_preparedTaskId = newTaskId;
    setError({});
    setStatus(QStringLiteral("已创建新的尝试；请复核完整请求后再次确认发送。"));
    emit stateChanged();
    return newTaskId;
}

void AiGenerationController::clearError()
{
    setError({});
}

QVariantMap AiGenerationController::findProfile(const QString& profileId) const
{
    if (m_settingsController == nullptr || profileId.isEmpty()) {
        return {};
    }
    for (const QVariant& value : m_settingsController->profiles()) {
        const QVariantMap profile = value.toMap();
        if (profile.value(QStringLiteral("id")).toString() == profileId) {
            return profile;
        }
    }
    return {};
}

void AiGenerationController::setError(const QString& message)
{
    if (m_errorMessage == message) {
        return;
    }
    m_errorMessage = message;
    emit stateChanged();
}

void AiGenerationController::setStatus(const QString& message)
{
    if (m_statusMessage == message) {
        return;
    }
    m_statusMessage = message;
    emit stateChanged();
}

void AiGenerationController::onCompletion(const QString& networkTaskId,
                                          const QStringList& candidates,
                                          const QVariantMap& usage)
{
    const QString taskId = m_networkTasks.take(networkTaskId);
    if (taskId.isEmpty()) {
        return;
    }
    QString candidateText;
    const QVariantMap task = m_projectController != nullptr
                                 ? m_projectController->aiTask(taskId) : QVariantMap{};
    const QJsonObject manifest = QJsonDocument::fromJson(
        task.value(QStringLiteral("contextManifestJson")).toString().toUtf8()).object();
    const int requestedCount = manifest.value(QStringLiteral("candidateCount")).toInt(1);
    const bool isBibleUpdate = task.value(QStringLiteral("operation")).toString()
                               == QStringLiteral("bible_update_suggest");
    const bool needsSceneReviewState = task.value(QStringLiteral("operation")).toString()
                                           == QStringLiteral("script_generate")
                                       && task.value(QStringLiteral("targetType")).toString()
                                              == QStringLiteral("scene");
    QString encodeError;
    bool encoded = false;
    if (isBibleUpdate && requestedCount > 1) {
        if (!candidates.isEmpty()) {
            QJsonArray candidateTexts;
            for (const QString& candidate : candidates) {
                candidateTexts.append(candidate);
            }
            candidateText = QString::fromUtf8(QJsonDocument(QJsonObject{
                {QStringLiteral("format"), QStringLiteral("sceneforge.bible-update-candidates.v1")},
                {QStringLiteral("selectedIndex"), 0},
                {QStringLiteral("candidates"), candidateTexts}
            }).toJson(QJsonDocument::Compact));
            encoded = true;
        }
    } else if (requestedCount <= 1 && !needsSceneReviewState) {
        encoded = !candidates.isEmpty();
        if (encoded) {
            candidateText = candidates.first();
        }
    } else {
        encoded = project::encodeScriptCandidates(candidates, 0,
                                                   &candidateText, &encodeError);
    }
    if (!encoded) {
        if (m_projectController != nullptr) {
            m_projectController->failAiTask(taskId, QStringLiteral("malformed_response"),
                                            encodeError.isEmpty()
                                                ? QStringLiteral("服务没有返回可保存的文本候选。")
                                                : encodeError);
        }
        setError(encodeError.isEmpty() ? QStringLiteral("服务没有返回可保存的文本候选。")
                                       : encodeError);
        setStatus(QStringLiteral("候选无效；正式内容未改变。"));
        emit stateChanged();
        return;
    }
    if (m_projectController != nullptr
        && m_projectController->completeAiTask(taskId, candidateText, usage)) {
        setStatus(QStringLiteral("已保存生成候选；正式剧本和创作圣经尚未改变。"));
        setError({});
    } else if (m_projectController != nullptr) {
        const QString error = m_projectController->errorMessage();
        const bool rejected = m_projectController->aiTask(taskId)
                                  .value(QStringLiteral("status")).toString() == QStringLiteral("running");
        // 校验拒绝尚未改变任务；落盘失败则已保留 succeeded 候选供重试保存。
        if (rejected) m_projectController->failAiTask(taskId, QStringLiteral("invalid_response"), error);
        setError(error);
        setStatus(rejected ? QStringLiteral("服务候选未通过校验，任务已失败；请缩小生成范围后重试。")
                           : QStringLiteral("服务已返回结果，但本地候选保存失败；请检查保存状态。"));
    }
    emit stateChanged();
}

void AiGenerationController::onFailure(const QString& networkTaskId,
                                       const QString& category,
                                       const QString& message)
{
    const QString taskId = m_networkTasks.take(networkTaskId);
    if (taskId.isEmpty()) {
        return;
    }
    if (m_projectController != nullptr) {
        m_projectController->failAiTask(taskId, category, message);
        if (category != QStringLiteral("cancelled")) {
            setError(message);
        }
    }
    setStatus(category == QStringLiteral("cancelled")
                  ? QStringLiteral("已请求取消；远端是否停止处理无法确认。")
                  : QStringLiteral("生成失败；正式内容未改变。"));
    emit stateChanged();
}

} // namespace sceneforge::ai
