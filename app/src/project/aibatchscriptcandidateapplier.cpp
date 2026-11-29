#include "aibatchscriptcandidateapplier.h"

#include "scriptcandidatecodec.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QUuid>

#include <algorithm>
#include <utility>

namespace sceneforge::project {
namespace {

QString contentHash(const QString& text)
{
    return QString::fromLatin1(QCryptographicHash::hash(
        text.toUtf8(), QCryptographicHash::Sha256).toHex());
}

} // namespace

bool AiBatchScriptCandidateApplier::apply(ProjectDraft& draft,
                                         const AiGenerationTaskDraft& task,
                                         QStringList* affectedEpisodeIds,
                                         QString* errorMessage)
{
    const auto fail = [errorMessage](const QString& message) {
        if (errorMessage != nullptr) {
            *errorMessage = message;
        }
        return false;
    };
    if (affectedEpisodeIds == nullptr || task.candidateText.toUtf8().size() > 2000000) {
        return fail(QStringLiteral("批量剧本候选超出限制或接收目标不可用。"));
    }

    const QJsonObject manifest = QJsonDocument::fromJson(
        task.contextManifestJson.toUtf8()).object();
    const QJsonArray expected = manifest.value(
        QStringLiteral("targetScriptBlocks")).toArray();
    QString candidateText = task.candidateText;
    const QJsonObject candidateEnvelope = QJsonDocument::fromJson(
        candidateText.toUtf8()).object();
    if (candidateEnvelope.value(QStringLiteral("format")).toString()
            == QStringLiteral("sceneforge.script-candidates.v1")
        || manifest.value(QStringLiteral("candidateCount")).toInt(1) > 1) {
        QStringList candidates;
        int selectedIndex = -1;
        QString acceptedText;
        QString decodeError;
        if (!decodeScriptCandidates(candidateText, &candidates, &selectedIndex,
                                    &decodeError, &acceptedText)) {
            return fail(decodeError);
        }
        candidateText = acceptedText.isEmpty()
                            ? candidates.at(selectedIndex) : acceptedText;
    }

    const QJsonDocument candidateDocument = QJsonDocument::fromJson(candidateText.toUtf8());
    const QJsonObject candidateRoot = candidateDocument.object();
    const QJsonArray generated = candidateRoot.value(QStringLiteral("blocks")).toArray();
    if (!candidateDocument.isObject()
        || candidateRoot.value(QStringLiteral("format")).toString()
               != QStringLiteral("sceneforge.script-block-rewrites.v1")
        || expected.isEmpty() || generated.size() != expected.size()
        || expected.size() > 10000) {
        return fail(QStringLiteral("批量改写候选的格式或段落数量无效，正式剧本未改变。"));
    }

    struct Replacement {
        EpisodeDraft* episode = nullptr;
        ScriptBlockDraft* block = nullptr;
        QString text;
    };
    QList<Replacement> replacements;
    QSet<QString> seenIds;
    replacements.reserve(expected.size());
    affectedEpisodeIds->clear();

    for (qsizetype index = 0; index < expected.size(); ++index) {
        const QJsonObject identity = expected.at(index).toObject();
        const QJsonObject rewrite = generated.at(index).toObject();
        const QString blockId = identity.value(QStringLiteral("blockId")).toString();
        const QString text = rewrite.value(QStringLiteral("text")).toString();
        if (blockId.isEmpty() || seenIds.contains(blockId)
            || rewrite.value(QStringLiteral("blockId")).toString() != blockId
            || !rewrite.value(QStringLiteral("text")).isString()
            || text.trimmed().isEmpty() || text.size() > 500000) {
            return fail(QStringLiteral("批量改写候选包含重复、缺失或无效段落，正式剧本未改变。"));
        }
        seenIds.insert(blockId);

        EpisodeDraft* episode = nullptr;
        ScriptBlockDraft* block = nullptr;
        for (EpisodeDraft& item : draft.episodes) {
            const auto found = std::find_if(item.scriptBlocks.begin(), item.scriptBlocks.end(),
                                            [&blockId](const ScriptBlockDraft& value) {
                                                return value.id == blockId;
                                            });
            if (found != item.scriptBlocks.end()) {
                episode = &item;
                block = &*found;
                break;
            }
        }
        if (episode == nullptr || block == nullptr
            || episode->id != identity.value(QStringLiteral("episodeId")).toString()
            || episode->title != identity.value(QStringLiteral("episodeTitle")).toString()
            || block->sceneId != identity.value(QStringLiteral("sceneId")).toString()
            || block->blockType != identity.value(QStringLiteral("blockType")).toString()
            || block->sortOrder != identity.value(QStringLiteral("sortOrder")).toInt(-1)
            || contentHash(block->text)
                   != identity.value(QStringLiteral("contentSha256")).toString()) {
            return fail(QStringLiteral("批量改写目标在生成后发生变化；请重新生成，正式剧本未改变。"));
        }

        const bool inTarget = task.targetType == QStringLiteral("project")
            || (task.targetType == QStringLiteral("episode")
                && episode->id == task.targetId)
            || (task.targetType == QStringLiteral("scene")
                && block->sceneId == task.targetId);
        if (!inTarget) {
            return fail(QStringLiteral("批量改写候选包含目标范围之外的段落，正式剧本未改变。"));
        }
        replacements.append(Replacement{episode, block, text});
        if (!affectedEpisodeIds->contains(episode->id)) {
            affectedEpisodeIds->append(episode->id);
        }
    }

    // 重新枚举目标范围，确保生成后新增或移除的段落也会使候选过期。
    QStringList currentTargetIds;
    for (const EpisodeDraft& episode : draft.episodes) {
        if (task.targetType == QStringLiteral("episode") && episode.id != task.targetId) {
            continue;
        }
        for (const ScriptBlockDraft& block : episode.scriptBlocks) {
            const bool inTarget = task.targetType == QStringLiteral("project")
                || task.targetType == QStringLiteral("episode")
                || (task.targetType == QStringLiteral("scene")
                    && block.sceneId == task.targetId);
            if (inTarget && !block.text.trimmed().isEmpty()) {
                currentTargetIds.append(block.id);
            }
        }
    }
    if (currentTargetIds.size() != expected.size()) {
        return fail(QStringLiteral("批量改写目标的段落数量已变化；请重新生成，正式剧本未改变。"));
    }
    for (qsizetype index = 0; index < expected.size(); ++index) {
        if (currentTargetIds.at(index)
            != expected.at(index).toObject().value(QStringLiteral("blockId")).toString()) {
            return fail(QStringLiteral("批量改写目标顺序已变化；请重新生成，正式剧本未改变。"));
        }
    }

    // 所有身份和正文快照校验通过后，先保存受影响剧集的完整原稿，再统一改写。
    for (EpisodeDraft& episode : draft.episodes) {
        if (!affectedEpisodeIds->contains(episode.id)) {
            continue;
        }
        ScriptVersionDraft backup;
        backup.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        backup.language = episode.brief.language;
        backup.versionType = QStringLiteral("user_edit");
        backup.contentStatus = episode.contentStatus == QStringLiteral("confirmed")
                                   ? QStringLiteral("confirmed")
                                   : QStringLiteral("draft");
        for (const ScriptBlockDraft& source : episode.scriptBlocks) {
            ScriptBlockDraft copy = source;
            copy.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            backup.blocks.append(copy);
        }
        episode.scriptVersions.append(backup);
    }
    for (const Replacement& replacement : replacements) {
        replacement.block->text = replacement.text;
        replacement.block->contentStatus = QStringLiteral("draft");
    }
    return true;
}

} // namespace sceneforge::project
