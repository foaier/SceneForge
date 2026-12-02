#include "projectcontroller.h"
#include "sceneextraction.h"
#include <QJsonObject>
#include <QUuid>
#include <algorithm>

namespace sceneforge::project {
QVariantMap ProjectController::sceneExtractionSuggestions(const QVariantMap& baseline)
{
    const auto id = baseline.value("scene").toMap().value("id").toString();
    const auto current = sceneDetailsSnapshot(id);
    if (current.isEmpty() || QJsonObject::fromVariantMap(baseline) != QJsonObject::fromVariantMap(current)) {
        setError(QStringLiteral("场次或剧本依据已变化，请重新打开场次信息。")); return {};
    }
    QList<ScriptBlockDraft> blocks;
    for (const auto& block : selectedEpisode()->scriptBlocks) if (block.sceneId == id) blocks.append(block);
    clearError();
    return suggestSceneBreakdown(blocks, m_draft.bibleItems);
}

QVariantMap ProjectController::unassignedSceneExtractionPreview() const
{
    const auto* episode = selectedEpisode();
    if (!episode) return {};
    QVariantList groups;
    QVariantMap group;
    QStringList ids, text;
    const auto finish = [&] {
        if (ids.isEmpty()) return;
        group.insert("blockIds", ids);
        group.insert("source", text.join(QStringLiteral("\n\n")));
        groups.append(group);
        group.clear(); ids.clear(); text.clear();
    };
    for (const auto& block : episode->scriptBlocks) {
        // 已手工关联的段落不重新分配；每个连续的无归属片段独立保留。
        if (!block.sceneId.isEmpty()) { finish(); continue; }
        if (block.blockType == QStringLiteral("scene_heading")) finish();
        if (group.isEmpty()) group.insert("title", block.blockType == QStringLiteral("scene_heading")
            ? block.text : QStringLiteral("未识别场景标题（待核对）"));
        ids.append(block.id); text.append(block.text);
    }
    finish();
    return {{"baseline", storyStructureSnapshot()}, {"groups", groups}};
}

bool ProjectController::applyUnassignedSceneExtraction(const QVariantMap& preview, const QVariantList& titles)
{
    if (!ensureNoPackageTask()) return false;
    const auto current = unassignedSceneExtractionPreview();
    const auto groups = current.value("groups").toList();
    if (groups.isEmpty() || QJsonObject::fromVariantMap(current) != QJsonObject::fromVariantMap(preview)
        || titles.size() != groups.size()) {
        setError(QStringLiteral("抽取依据已变化或没有未关联段落，请重新预览。")); return false;
    }
    auto candidate = m_draft;
    auto ep = std::find_if(candidate.episodes.begin(), candidate.episodes.end(), [&](const auto& item) { return item.id == currentEpisodeId(); });
    for (qsizetype i = 0; i < groups.size(); ++i) {
        if (titles[i].metaType().id() != QMetaType::QString || titles[i].toString().trimmed().isEmpty() || titles[i].toString().size() > 1000) {
            setError(QStringLiteral("请为每个候选场次填写 1–1000 字符的标题。")); return false;
        }
        SceneDraft scene;
        scene.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        scene.sortOrder = static_cast<int>(ep->scenes.size());
        scene.title = titles[i].toString();
        scene.contentStatus = QStringLiteral("suggestion");
        const auto ids = groups[i].toMap().value("blockIds").toStringList();
        QList<ScriptBlockDraft> related;
        for (auto& block : ep->scriptBlocks) if (ids.contains(block.id)) {
            block.sceneId = scene.id;
            block.contentStatus = QStringLiteral("draft");
            related.append(block);
        }
        QString error;
        const auto values = suggestSceneBreakdown(related, m_draft.bibleItems).value("values").toMap();
        if (!readSceneBreakdown(QJsonObject::fromVariantMap(values), &scene.breakdown, &error)) { setError(error); return false; }
        ep->scenes.append(scene);
    }
    ep->contentStatus = candidate.contentStatus = QStringLiteral("draft");
    QString error;
    if (!m_repository.saveDraft(candidate, &error)) { setError(error); return false; }
    m_draft = std::move(candidate);
    ++m_structureRevision;
    markSaved(); emit draftChanged(); emit episodeChanged(); refreshHistory(); refreshStoryImpacts();
    setOperationMessage(QStringLiteral("场次候选已建立，请逐场核对地点、时间、人物、道具和情绪目标。"));
    return true;
}
} // 命名空间 sceneforge::project
