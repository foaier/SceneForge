#include "editsequencestructure.h"
#include "projectdraft.h"
#include "sequencesync.h"
#include "sequencemulticam.h"
#include <QUuid>

namespace sceneforge::project {
namespace {
QString newId() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
}
void copyEpisodeEditSequences(ProjectDraft* draft, const QString& sourceEpisode, const QString& targetEpisode,
    const QHash<QString, QString>& shots, const QHash<QString, QString>& lines,
    const QHash<QString, QString>& cues, const QHash<QString, QString>& candidates, const QHash<QString, QString>& subtitles,
    const QHash<QString, QString>& scenes, const QHash<QString, QString>& references)
{
    QHash<QString, QString> sequences, versions, items, units;
    for (const auto& sequence : draft->editSequences) if (sequence.episodeId == sourceEpisode) {
        if (!sequences.contains(sequence.sequenceId)) sequences.insert(sequence.sequenceId, newId());
        versions.insert(sequence.versionId, newId());
    }
    QList<EditSequenceDraft> copies;
    for (auto sequence : draft->editSequences) {
        if (sequence.episodeId != sourceEpisode) continue;
        const auto original = sequence;
        QMap<QString, QString> synchronizationIds;
        const auto scope = sequence.sequenceId + QLatin1Char('/');
        const auto remap = [&](const QString& value) {
            const auto key = scope + value;
            if (!items.contains(key)) items.insert(key, newId());
            synchronizationIds.insert(value, items.value(key));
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
        for (auto& link : sequence.subtitleBindings) {
            link.id = remap(link.id);
            if (subtitles.contains(link.trackId) && link.origin && link.origin->episodeId == sourceEpisode)
                link.origin->episodeId = targetEpisode;
            link.trackId = subtitles.value(link.trackId, link.trackId);
            // 外部分集的来源可能未变，复制后仍须单独确认新分集中的时间关系。
            link.timelineDigest = QString(64, QLatin1Char('0'));
        }
        for (auto& track : sequence.graphicTracks) {
            track.id = remap(track.id);
            for (auto& clip : track.clips) {
                clip.id = remap(clip.id);
                if (clip.image) clip.image->referenceId = references.value(clip.image->referenceId, clip.image->referenceId);
            }
        }
        for (auto& annotation : sequence.annotations) annotation.id = remap(annotation.id);
        for (auto& locked : sequence.lockedIds) locked = remap(locked);
        for (auto& group : sequence.groups) {
            group.id = remap(group.id);
            if (!units.contains(group.unitId)) units.insert(group.unitId, newId());
            group.unitId = units.value(group.unitId);
            if (group.kind == "shot") group.sourceId = shots.value(group.sourceId, group.sourceId);
            if (group.kind == "scene") group.sourceId = scenes.value(group.sourceId, group.sourceId);
            // 角色设定属于作品，全体分集共用同一稳定身份。
            for (auto& member : group.memberIds) member = remap(member);
        }
        for (auto& group : sequence.syncGroups) {
            group.id = remap(group.id); group.referenceId = remap(group.referenceId);
            for (auto& member : group.members) member.contentId = remap(member.contentId);
        }
        remapSequenceSyncSources(original, &sequence, synchronizationIds);
        for (const auto& group : sequence.multicamGroups) {
            remap(group.id); remap(group.syncGroupId); remap(group.audioId); remap(group.outputTrackId);
            for (const auto& camera : group.cameraIds) remap(camera);
        }
        remapSequenceMulticam(&sequence, synchronizationIds);
        for (auto& transition : sequence.videoTransitions) {
            transition.id = remap(transition.id);
            if (!transition.leftClipId.isEmpty()) transition.leftClipId = synchronizationIds.value(transition.leftClipId, transition.leftClipId);
            if (!transition.rightClipId.isEmpty()) transition.rightClipId = synchronizationIds.value(transition.rightClipId, transition.rightClipId);
        }
        for (auto& record : sequence.productionRecords) {
            record.id = remap(record.id);
            const auto mapped = record.targetKind == "scene" ? scenes.value(record.targetId) : shots.value(record.targetId);
            if (record.episodeId == sourceEpisode && !mapped.isEmpty()) { record.episodeId = targetEpisode; record.targetId = mapped; }
            for (auto& material : record.replacements) if (material.kind == "visual")
                material.referenceId = references.value(material.referenceId, material.referenceId);
            // 新分集拥有独立剪辑内容与身份，保留原标记但必须重新核对，不继承完成确认。
            record.basisDigest = QString(64, QLatin1Char('0'));
        }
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
