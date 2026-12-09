#include "editsequence.h"
#include "sequencesync.h"
#include "sequencemulticam.h"
#include "editsequencetiming.h"
#include "sequencegroups.h"
#include "sequencelocks.h"
#include "../media/frameratemapping.h"

#include <QSet>
#include <QUuid>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace sceneforge::project {
namespace {
bool identity(const QString& value, bool optional = false)
{
    if (optional && value.isEmpty()) return true;
    const auto uuid = QUuid::fromString(value);
    return !uuid.isNull() && uuid.toString(QUuid::WithoutBraces) == value;
}
bool text(const QString& value, int limit)
{ return !value.trimmed().isEmpty() && value.size() <= limit && !value.contains(QChar::Null); }
bool sourceValid(const SequenceSource& source)
{
    return identity(source.assetId) && identity(source.probeRevisionId)
        && source.streamIndex >= 0 && source.streamIndex <= 255 && source.sha256.size() == 64
        && std::all_of(source.sha256.cbegin(), source.sha256.cend(), [](QChar c) {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        });
}
bool fail(QString* error, const QString& message)
{ if (error) *error = message; return false; }
}

qint64 sequenceVideoFrameCount(const SequenceVideoClip& clip, media::FrameRate rate)
{
    return clip.timelineFrames > 0 ? clip.timelineFrames
        : naturalSequenceVideoFrames(clip, rate);
}

bool validateEditSequence(const EditSequenceDraft& sequence, QString* error)
{
    if (error) error->clear();
    if (!identity(sequence.sequenceId) || !identity(sequence.versionId) || !identity(sequence.revisionId)
        || !identity(sequence.episodeId) || !identity(sequence.parentVersionId, true)
        || sequence.parentVersionId == sequence.versionId || !text(sequence.name, 200) || !text(sequence.language, 80))
        return fail(error, QStringLiteral("剪辑序列的身份、版本、名称或语言无效。"));
    if (sequence.width < 16 || sequence.width > 8192 || sequence.height < 16 || sequence.height > 8192
        || sequence.sampleRate != 48000 || (sequence.channels != 1 && sequence.channels != 2)
        || sequence.videoTracks.size() + sequence.audioTracks.size() + sequence.graphicTracks.size() > 128 || sequence.subtitleBindings.size() > 128
        || sequence.annotations.size() > 10000)
        return fail(error, QStringLiteral("剪辑序列画面规格、采样率或轨道数量超出当前范围。"));
    try {
        const media::FrameTime clock(sequence.frameRate);
        if (clock.rate() != sequence.frameRate)
            return fail(error, QStringLiteral("剪辑帧率必须以约分后的有理数保存。"));
        QSet<QString> ids;
        const auto add = [&](const QString& value) {
            if (!identity(value) || ids.contains(value)) return false;
            ids.insert(value); return true;
        };
        if (!add(sequence.sequenceId) || !add(sequence.versionId) || !add(sequence.revisionId))
            return fail(error, QStringLiteral("序列、版本与修订身份不能重复。"));
        qsizetype count = 0;
        for (const auto& track : sequence.videoTracks) {
            count += track.clips.size();
            if (!add(track.id) || !text(track.name, 200) || count > 10000)
                return fail(error, QStringLiteral("视频轨身份、名称或片段数量无效。"));
            QList<QPair<qint64, qint64>> intervals;
            for (const auto& clip : track.clips) {
                const media::FrameTime sourceClock(clip.sourceRate);
                if (!add(clip.id) || !identity(clip.shotId, true) || !sourceValid(clip.source)
                    || sourceClock.rate() != clip.sourceRate
                    || clip.sourceFrameCount <= 0 || clip.sourceFrameCount > sourceClock.maximumFrame()
                    || clip.sourceIn < 0 || clip.sourceOut <= clip.sourceIn || clip.sourceOut > clip.sourceFrameCount
                    || clip.startFrame < 0 || clip.startFrame > clock.maximumFrame() || clip.timelineFrames < 0
                    || !validSequenceVideoRetime(clip))
                    return fail(error, QStringLiteral("视频片段身份、实际帧范围或帧率无效。"));
                const auto natural = naturalSequenceVideoFrames(clip, sequence.frameRate);
                const auto duration = sequenceVideoFrameCount(clip, sequence.frameRate);
                if (duration <= 0 || duration > clock.maximumFrame() - clip.startFrame
                    || (clip.window ? !validSequenceVideoWindow(clip, sequence.frameRate) : clip.timing ? !validSequenceVideoTiming(clip, sequence.frameRate)
                        : (clip.timelineFrames && (duration < natural - 1 || duration > natural + 1))))
                    return fail(error, QStringLiteral("视频片段的时间线长度超出范围或帧率对齐边界；不能用长度设置改变素材速度。"));
                intervals.append({clip.startFrame, clip.startFrame + duration});
                if (!validateSequenceVideoEffects(clip.effects, clip.sourceFrameCount, error)) return false;
            }
            std::sort(intervals.begin(), intervals.end());
            for (qsizetype index = 1; index < intervals.size(); ++index)
                if (intervals[index].first < intervals[index - 1].second)
                    return fail(error, QStringLiteral("同一视频轨的片段重叠；请调整位置或放入独立轨道。"));
        }
        const auto maximumSample = clock.sampleAt(clock.maximumFrame(), sequence.sampleRate);
        for (const auto& binding : sequence.subtitleBindings) {
            if (binding.style && !validateSequenceSubtitleStyle(*binding.style,error)) return false;
            if (binding.origin && (!identity(binding.origin->episodeId) || !text(binding.origin->language, 80)))
                return fail(error, QStringLiteral("字幕复用来源的分集或语言无效。"));
            if (!add(binding.id) || !identity(binding.trackId) || !identity(binding.trackRevisionId)
                || binding.timelineDigest.size() != 64 || QByteArray::fromHex(binding.timelineDigest.toLatin1()).toHex() != binding.timelineDigest.toLatin1()
                || binding.sourceInMilliseconds < 0 || binding.sourceOutMilliseconds <= binding.sourceInMilliseconds
                || binding.sourceOutMilliseconds > 86400000 || binding.startSample < 0 || binding.startSample > maximumSample
                || (binding.sourceOutMilliseconds - binding.sourceInMilliseconds) * 48 > maximumSample - binding.startSample)
                return fail(error, QStringLiteral("字幕关联的身份、修订或时间映射无效。"));
        }
        std::size_t automationKeys = 0;
        const auto envelopeValid = [&](const media::AudioEnvelope& envelope) {
            automationKeys += envelope.gainDb.keys.size() + envelope.balance.keys.size();
            std::string failure;
            if (!media::validateAudioEnvelope(envelope,&failure)) return fail(error,QString::fromStdString(failure));
            if (automationKeys > 100000) return fail(error,QStringLiteral("声音自动化关键点合计超过 100000 个。"));
            return true;
        };
        for (const auto& track : sequence.audioTracks) {
            count += track.clips.size();
            if (!add(track.id) || !text(track.name, 200) || count > 10000)
                return fail(error, QStringLiteral("声音轨身份、名称或片段数量无效。"));
            if (track.automation && !envelopeValid(*track.automation)) return false;
            if (!validateSequenceAudioEffects(track.effects, error)) return false;
            for (const auto& clip : track.clips) {
                if (!add(clip.id) || !sourceValid(clip.source) || !identity(clip.dialogueId, true)
                    || !identity(clip.soundCueId, true) || !identity(clip.candidateId, true)
                    || (!clip.dialogueId.isEmpty() && !clip.soundCueId.isEmpty())
                    || (clip.candidateId.isEmpty() != (clip.dialogueId.isEmpty() && clip.soundCueId.isEmpty()))
                    || clip.sourceSampleRate < 8000 || clip.sourceSampleRate > 192000
                    || clip.sourceSampleCount <= 0 || clip.sourceSampleCount > 86400LL * clip.sourceSampleRate
                    || clip.sourceIn < 0 || clip.sourceOut <= clip.sourceIn || clip.sourceOut > clip.sourceSampleCount
                    || clip.startSample < 0 || clip.startSample > maximumSample || !std::isfinite(clip.gainDb)
                    || clip.gainDb < -60 || clip.gainDb > 12)
                    return fail(error, QStringLiteral("声音片段来源、候选关系或实际采样范围无效。"));
                if (!validSequenceAudioWindow(clip) || sequenceAudioSampleCount(clip) > maximumSample - clip.startSample)
                    return fail(error, QStringLiteral("声音片段超过序列的实际时间范围。"));
                if (!validateSequenceAudioAutomation(clip,error)
                    || (clip.automation && !envelopeValid(clip.automation->envelope))) return false;
            }
        }
        for (const auto& item : sequence.annotations) {
            if (!add(item.id) || (item.kind != "marker" && item.kind != "note" && item.kind != "todo")
                || !text(item.title, 200) || item.body.size() > 6000 || item.body.contains(QChar::Null)
                || (item.completed && item.kind != "todo") || !media::validFrameBoundary(item.position)
                || item.position.numerator < 0 || media::frameAtBoundary(item.position, sequence.frameRate) >= clock.maximumFrame())
                return fail(error, QStringLiteral("标记、注释或待办的身份、内容、状态或时间位置无效。"));
        }
        if (!validateSequenceGraphics(sequence.graphicTracks, sequence.frameRate, &ids, &count, error)
            || !validateSequenceGroups(sequence, &ids, error) || !validateSequenceLocks(sequence, error)
            || !validateSequenceProductionRecords(sequence.productionRecords, &ids, error)
            || !validateSequenceSyncGroups(sequence, &ids, error)
            || !validateSequenceMulticam(sequence, &ids, error)
            || !validateSequenceVideoTransitions(sequence.videoTransitions, &ids, error)) return false;
        QSet<QString> videoIds;
        for (const auto& track : sequence.videoTracks) for (const auto& clip : track.clips) videoIds.insert(clip.id);
        for (const auto& transition : sequence.videoTransitions)
            for (const auto& endpoint : {transition.leftClipId, transition.rightClipId})
                if (ids.contains(endpoint) && !videoIds.contains(endpoint))
                    return fail(error, QStringLiteral("画面转场不能引用声音、字幕、轨道或其他非视频对象。"));
    } catch (const std::exception&) {
        return fail(error, QStringLiteral("剪辑帧率、声音采样率或时间范围无效。"));
    }
    return true;
}

} // 命名空间 sceneforge::project
