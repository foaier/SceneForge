#include "editsequencestructure.h"
#include "projectdraft.h"
#include <QUuid>

namespace sceneforge::project {
namespace {
QString newId() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
}
void copyEpisodeEditSequences(ProjectDraft* draft, const QString& sourceEpisode, const QString& targetEpisode,
    const QHash<QString, QString>& shots, const QHash<QString, QString>& lines,
    const QHash<QString, QString>& cues, const QHash<QString, QString>& candidates, const QHash<QString, QString>& subtitles)
{
    QHash<QString, QString> sequences, versions, items;
    for (const auto& sequence : draft->editSequences) if (sequence.episodeId == sourceEpisode) {
        if (!sequences.contains(sequence.sequenceId)) sequences.insert(sequence.sequenceId, newId());
        versions.insert(sequence.versionId, newId());
    }
    QList<EditSequenceDraft> copies;
    for (auto sequence : draft->editSequences) {
        if (sequence.episodeId != sourceEpisode) continue;
        const auto scope = sequence.sequenceId + QLatin1Char('/');
        const auto remap = [&](const QString& value) {
            const auto key = scope + value;
            if (!items.contains(key)) items.insert(key, newId());
            return items.value(key);
        };
        sequence.sequenceId = sequences.value(sequence.sequenceId);
        sequence.versionId = versions.value(sequence.versionId);
        sequence.parentVersionId = versions.value(sequence.parentVersionId, sequence.parentVersionId);
        sequence.revisionId = newId(); sequence.episodeId = targetEpisode;
        for (auto& track : sequence.videoTracks) {
            track.id = remap(track.id);
            for (auto& clip : track.clips) { clip.id = remap(clip.id); clip.shotId = shots.value(clip.shotId, clip.shotId); }
        }
        for (auto& track : sequence.audioTracks) {
            track.id = remap(track.id);
            for (auto& clip : track.clips) {
                clip.id = remap(clip.id);
                clip.dialogueId = lines.value(clip.dialogueId, clip.dialogueId);
                clip.soundCueId = cues.value(clip.soundCueId, clip.soundCueId);
                clip.candidateId = candidates.value(clip.candidateId, clip.candidateId);
            }
        }
        for (auto& link : sequence.subtitleBindings) { link.id = remap(link.id); link.trackId = subtitles.value(link.trackId, link.trackId); }
        // 已删除的旧来源保留原身份；复制后的字幕来源/时间映射需显式复核。
        copies.append(std::move(sequence));
    }
    draft->editSequences.append(copies);
}
void relocateEpisodeEditSequences(ProjectDraft* draft, const QString& sourceEpisode, const QString& targetEpisode)
{
    for (auto& sequence : draft->editSequences) if (sequence.episodeId == sourceEpisode) {
        // 合集只调整归属，保留每份实际序列的独立零点，不按计划时长拼接。
        sequence.episodeId = targetEpisode;
        sequence.revisionId = newId();
    }
}
} // 命名空间 sceneforge::project
