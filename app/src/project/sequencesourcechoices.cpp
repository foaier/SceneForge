#include "sequencesourcechoices.h"
#include <QSet>
#include <algorithm>

namespace sceneforge::project {
QList<SequenceSourceChoice> sequenceSourceChoices(const ProjectDraft& draft, const EditSequenceDraft& sequence, const QString& mediaType)
{
    QList<SequenceSourceChoice> choices; QSet<QString> candidates, choiceKeys;
    for (const auto& line : draft.dialogueLines) for (const auto& audio : line.audioCandidates) candidates.insert(audio.assetId);
    for (const auto& cue : draft.soundCues) for (const auto& audio : cue.candidates) candidates.insert(audio.assetId);
    const auto append = [&](SequenceSourceChoice choice, const QString& assetId) {
        if (choiceKeys.contains(choice.key)) return;
        const auto asset = std::find_if(draft.mediaAssets.cbegin(), draft.mediaAssets.cend(), [&](const auto& a) { return a.id == assetId && a.mediaType == mediaType; });
        if (asset != draft.mediaAssets.cend()) { choiceKeys.insert(choice.key); choice.asset = *asset; choices.append(std::move(choice)); }
    };
    if (mediaType == "audio") {
        for (const auto& line : draft.dialogueLines) if (line.episodeId == sequence.episodeId && line.language == sequence.language)
            for (const auto& audio : line.audioCandidates) if (audio.status == "accepted") {
                SequenceSourceChoice choice; choice.key = "dialogue:" + line.id + ":" + audio.id;
                choice.label = QStringLiteral("对白 · ") + line.text.left(50) + " · " + audio.title;
                choice.dialogueId = line.id; choice.candidateId = audio.id; choice.sourceIn = audio.firstFrame; choice.sourceOut = audio.endFrame;
                append(choice, audio.assetId);
            }
        for (const auto& cue : draft.soundCues) if (cue.episodeId == sequence.episodeId && (cue.language.isEmpty() || cue.language == sequence.language))
            for (const auto& audio : cue.candidates) if (audio.status == "accepted") {
                SequenceSourceChoice choice; choice.key = "sound:" + cue.id + ":" + audio.id;
                choice.label = QStringLiteral("声音 · ") + cue.title + " · " + audio.title;
                choice.soundCueId = cue.id; choice.candidateId = audio.id; choice.sourceIn = audio.firstFrame; choice.sourceOut = audio.endFrame;
                append(choice, audio.assetId);
            }
    }
    QSet<QString> linked;
    if (mediaType == "video") for (const auto& episode : draft.episodes) if (episode.id == sequence.episodeId)
        for (const auto& shot : episode.shots) for (const auto& link : shot.mediaAssets) {
            SequenceSourceChoice choice; choice.key = "shot:" + shot.id + ":" + link.assetId;
            choice.label = QStringLiteral("镜头 · ") + shot.title; choice.shotId = shot.id;
            const auto before = choices.size(); append(choice, link.assetId);
            if (choices.size() != before) {
                choices.last().label += " · " + choices.last().asset.sourceName; linked.insert(link.assetId);
            }
        }
    // 视频容器内的声音流可独立选入声音轨，仍须由实际解码检查流类型。
    for (const auto& asset : draft.mediaAssets) if ((asset.mediaType == mediaType || (mediaType == "audio" && asset.mediaType == "video")) && !linked.contains(asset.id)
        && (mediaType != "audio" || !candidates.contains(asset.id))) {
        SequenceSourceChoice choice; choice.key = "asset:" + asset.id;
        choice.label = (mediaType == "audio" && asset.mediaType == "video" ? QStringLiteral("视频内声音 · ") : QStringLiteral("素材 · ")) + asset.sourceName;
        choice.asset = asset; choices.append(choice);
    }
    // 声音轨优先展示已登记声音，视频内声音作为补充，避免默认选中视频流。
    if (mediaType == "audio") std::stable_partition(choices.begin(), choices.end(), [](const auto& choice) {
        return choice.asset.mediaType == "audio";
    });
    return choices;
}
} // 命名空间 sceneforge::project
