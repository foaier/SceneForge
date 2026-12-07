#include "projectcontroller.h"
#include "dialoguemedialink.h"
#include "shotmediaasset.h"
#include <QJsonObject>
#include <algorithm>

namespace sceneforge::project {
QVariantMap ProjectController::dialogueMediaLinkStatus(const QString& lineId, const QString& candidateId) const
{
    const auto* line = findDialogueLine(m_draft, lineId);
    if (!line || line->episodeId != currentEpisodeId()) return {};
    const auto audio = std::find_if(line->audioCandidates.cbegin(), line->audioCandidates.cend(), [&](const auto& value) { return value.id == candidateId; });
    if (audio == line->audioCandidates.cend()) return {};
    QSet<QString> missing;
    const QStringList ids{audio->assetId, audio->mediaLink.value("videoAssetId").toString(), audio->mediaLink.value("subtitleAssetId").toString()};
    for (const auto& asset : m_draft.mediaAssets) if (ids.contains(asset.id) && shotMediaAssetFile(currentProjectPath(), asset).isEmpty()) missing.insert(asset.id);
    auto state = dialogueMediaLinkState(m_draft, *line, *audio, missing);
    state.insert("currentInput", dialogueMediaLinkInput(m_draft, *line, *audio));
    return state;
}
bool ProjectController::saveDialogueMediaLink(const QVariantMap& baseline, const QString& candidateId, const QVariantMap& link)
{
    if (!ensureNoPackageTask()) return false;
    const auto lineId = baseline.value("line").toMap().value("id").toString();
    const auto current = dialogueAudioSnapshot(lineId);
    if (current.isEmpty() || QJsonObject::fromVariantMap(current) != QJsonObject::fromVariantMap(baseline)) {
        setError(QStringLiteral("对白或录音候选已变化，请重新检查后保存关联。")); return false;
    }
    QString error;
    if (!validateDialogueMediaLink(link, &error)) { setError(error); return false; }
    auto candidate = m_draft;
    auto line = std::find_if(candidate.dialogueLines.begin(), candidate.dialogueLines.end(), [&](const auto& value) { return value.id == lineId; });
    auto audio = std::find_if(line->audioCandidates.begin(), line->audioCandidates.end(), [&](const auto& value) { return value.id == candidateId; });
    if (audio == line->audioCandidates.end()) { setError(QStringLiteral("录音候选不存在，未保存关联。")); return false; }
    audio->mediaLink = link;
    if (!link.isEmpty() && dialogueMediaLinkState(candidate, *line, *audio).value("status") != "linked") {
        setError(QStringLiteral("媒体关联与当前台词、片段、镜头或素材身份不一致，请重新检查。")); return false;
    }
    return commitAudioDraft(std::move(candidate), link.isEmpty() ? QStringLiteral("已移除本句的媒体关联，原件保持不变。") : QStringLiteral("已保存本句的画面与字幕关联，未修改原件。"));
}
} // 命名空间 sceneforge::project
