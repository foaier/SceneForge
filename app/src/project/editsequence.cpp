#include "editsequence.h"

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

bool validateEditSequence(const EditSequenceDraft& sequence, QString* error)
{
    if (error) error->clear();
    if (!identity(sequence.sequenceId) || !identity(sequence.versionId) || !identity(sequence.revisionId)
        || !identity(sequence.episodeId) || !identity(sequence.parentVersionId, true)
        || sequence.parentVersionId == sequence.versionId || !text(sequence.name, 200) || !text(sequence.language, 80))
        return fail(error, QStringLiteral("剪辑序列的身份、版本、名称或语言无效。"));
    if (sequence.width < 16 || sequence.width > 8192 || sequence.height < 16 || sequence.height > 8192
        || sequence.sampleRate != 48000 || sequence.videoTracks.size() + sequence.audioTracks.size() > 128 || sequence.subtitleBindings.size() > 128)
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
                    || sourceClock.rate() != clip.sourceRate || clip.sourceRate != sequence.frameRate
                    || clip.sourceFrameCount <= 0 || clip.sourceFrameCount > sourceClock.maximumFrame()
                    || clip.sourceIn < 0 || clip.sourceOut <= clip.sourceIn || clip.sourceOut > clip.sourceFrameCount
                    || clip.startFrame < 0 || clip.startFrame > clock.maximumFrame()
                    || clip.sourceOut - clip.sourceIn > clock.maximumFrame() - clip.startFrame)
                    return fail(error, QStringLiteral("视频片段身份、实际帧范围或帧率无效；当前需要相同固定帧率的来源。"));
                intervals.append({clip.startFrame, clip.startFrame + clip.sourceOut - clip.sourceIn});
            }
            std::sort(intervals.begin(), intervals.end());
            for (qsizetype index = 1; index < intervals.size(); ++index)
                if (intervals[index].first < intervals[index - 1].second)
                    return fail(error, QStringLiteral("同一视频轨的片段重叠；请调整位置或放入独立轨道。"));
        }
        const auto maximumSample = clock.sampleAt(clock.maximumFrame(), sequence.sampleRate);
        for (const auto& binding : sequence.subtitleBindings) {
            if (!add(binding.id) || !identity(binding.trackId) || !identity(binding.trackRevisionId)
                || binding.timelineDigest.size() != 64 || QByteArray::fromHex(binding.timelineDigest.toLatin1()).toHex() != binding.timelineDigest.toLatin1()
                || binding.sourceInMilliseconds < 0 || binding.sourceOutMilliseconds <= binding.sourceInMilliseconds
                || binding.sourceOutMilliseconds > 86400000 || binding.startSample < 0 || binding.startSample > maximumSample
                || (binding.sourceOutMilliseconds - binding.sourceInMilliseconds) * 48 > maximumSample - binding.startSample)
                return fail(error, QStringLiteral("字幕关联的身份、修订或时间映射无效。"));
        }
        for (const auto& track : sequence.audioTracks) {
            count += track.clips.size();
            if (!add(track.id) || !text(track.name, 200) || count > 10000)
                return fail(error, QStringLiteral("声音轨身份、名称或片段数量无效。"));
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
                if (media::FrameTime::resampledLength(clip.sourceOut - clip.sourceIn, clip.sourceSampleRate,
                        sequence.sampleRate) > maximumSample - clip.startSample)
                    return fail(error, QStringLiteral("声音片段超过序列的实际时间范围。"));
            }
        }
    } catch (const std::exception&) {
        return fail(error, QStringLiteral("剪辑帧率、声音采样率或时间范围无效。"));
    }
    return true;
}

} // 命名空间 sceneforge::project
