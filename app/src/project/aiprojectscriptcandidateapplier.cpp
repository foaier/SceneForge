#include "aiprojectscriptcandidateapplier.h"

#include "scriptcandidatecodec.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>

namespace sceneforge::project {

bool AiProjectScriptCandidateApplier::apply(ProjectDraft& draft,
                                          const AiGenerationTaskDraft& task,
                                          QString* errorMessage)
{
    const auto fail = [errorMessage](const QString& message) {
        if (errorMessage != nullptr) {
            *errorMessage = message;
        }
        return false;
    };
    const QJsonObject manifest = QJsonDocument::fromJson(
        task.contextManifestJson.toUtf8()).object();
    QString selectedText = task.candidateText;
    const QJsonObject root = QJsonDocument::fromJson(selectedText.toUtf8()).object();
    if (root.value(QStringLiteral("format")).toString()
            == QStringLiteral("sceneforge.script-candidates.v1")
        || manifest.value(QStringLiteral("candidateCount")).toInt(1) > 1) {
        QStringList candidates;
        int selectedIndex = -1;
        QString acceptedText;
        QString decodeError;
        if (!decodeScriptCandidates(selectedText, &candidates, &selectedIndex,
                                    &decodeError, &acceptedText)) {
            return fail(decodeError);
        }
        if (!acceptedText.isEmpty()) {
            return fail(QStringLiteral("全剧候选须选择完整方案并逐集编辑，不能使用段落组合稿。"));
        }
        selectedText = candidates.at(selectedIndex);
    }
    const QJsonDocument document = QJsonDocument::fromJson(selectedText.toUtf8());
    const QJsonObject candidate = document.object();
    const QJsonArray expectedEpisodes = manifest.value(QStringLiteral("targetEpisodes")).toArray();
    const QJsonArray generatedEpisodes = candidate.value(QStringLiteral("episodes")).toArray();
    if (!document.isObject()
        || candidate.value(QStringLiteral("format")).toString()
               != QStringLiteral("sceneforge.project-script.v1")
        || draft.episodes.isEmpty() || expectedEpisodes.size() != draft.episodes.size()
        || generatedEpisodes.size() != draft.episodes.size()) {
        return fail(QStringLiteral("全剧剧本候选的剧集数量或格式与生成时不一致，正式剧本未改变。"));
    }

    // 先验证每一集，再一次性追加版本，避免后续剧集无效时留下部分结果。
    QList<ScriptVersionDraft> versions;
    versions.reserve(draft.episodes.size());
    for (qsizetype index = 0; index < draft.episodes.size(); ++index) {
        const EpisodeDraft& episode = draft.episodes.at(index);
        const QJsonObject expected = expectedEpisodes.at(index).toObject();
        const QJsonObject generated = generatedEpisodes.at(index).toObject();
        const QString text = generated.value(QStringLiteral("text")).toString();
        if (expected.value(QStringLiteral("episodeId")).toString() != episode.id
            || expected.value(QStringLiteral("title")).toString() != episode.title
            || generated.value(QStringLiteral("episodeId")).toString() != episode.id
            || generated.value(QStringLiteral("title")).toString() != episode.title
            || !generated.value(QStringLiteral("text")).isString()
            || text.trimmed().isEmpty() || text.size() > 500000) {
            return fail(QStringLiteral("生成期间剧集列表已变化，或某集候选为空/无效；正式剧本未改变。"));
        }
        ScriptVersionDraft version;
        version.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        version.language = episode.brief.language;
        version.versionType = QStringLiteral("generated_candidate");
        version.contentStatus = QStringLiteral("candidate");
        ScriptBlockDraft block;
        block.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        block.blockType = QStringLiteral("unstructured_text");
        block.text = text;
        block.contentStatus = QStringLiteral("draft");
        version.blocks.append(block);
        versions.append(version);
    }
    for (qsizetype index = 0; index < draft.episodes.size(); ++index) {
        draft.episodes[index].scriptVersions.append(versions.at(index));
    }
    return true;
}

} // 命名空间 sceneforge::project
