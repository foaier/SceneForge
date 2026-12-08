#include "sequencesubtitles.h"
#include "sequencelocks.h"
#include "sequencemulticam.h"
#include "editsequencecodec.h"
#include "projectdraft.h"
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QSet>
#include <QUuid>
#include <algorithm>

namespace sceneforge::project {
namespace {
bool overlaps(qint64 start, qint64 end, qint64 otherStart, qint64 otherEnd) { return start < otherEnd && otherStart < end; }
const SubtitleTrackDraft* findTrack(const ProjectDraft& draft, const QString& trackId)
{
    for (const auto& track : draft.subtitleTracks) if (track.id == trackId) return &track;
    return nullptr;
}
bool localTrack(const EditSequenceDraft& sequence, const SubtitleTrackDraft& track)
{ return track.episodeId == sequence.episodeId && track.language.compare(sequence.language, Qt::CaseInsensitive) == 0; }
}
bool sequenceSubtitleOriginMatches(const EditSequenceDraft& sequence, const SequenceSubtitleBinding& binding, const SubtitleTrackDraft& track)
{
    const auto episode = binding.origin ? binding.origin->episodeId : sequence.episodeId;
    const auto language = binding.origin ? binding.origin->language : sequence.language;
    return track.episodeId == episode && track.language.compare(language, Qt::CaseInsensitive) == 0;
}
QString sequenceTimelineDigest(const EditSequenceDraft& sequence)
{
    auto copy = sequence; copy.subtitleBindings.clear(); copy.annotations.clear(); copy.groups.clear(); copy.lockedIds.clear(); copy.syncGroups.clear(); copy.productionRecords.clear(); QByteArray bytes;
    clearSequenceMulticam(&copy);
    if (!encodeEditSequence(copy, &bytes, nullptr)) return {};
    auto value = QJsonDocument::fromJson(bytes).object();
    for (const auto* field : {"sequenceId", "versionId", "revisionId", "parentVersionId", "episodeId", "name"}) value.remove(QLatin1String(field));
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(value).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
}
QVariantList sequenceSubtitleChoices(const ProjectDraft& draft, const EditSequenceDraft& sequence)
{
    QVariantList result;
    for (const auto& track : draft.subtitleTracks) {
        const auto local = localTrack(sequence, track);
        const auto used = std::any_of(sequence.subtitleBindings.cbegin(), sequence.subtitleBindings.cend(), [&](const auto& link) { return link.trackId == track.id; });
        if (!local && !used) continue;
        auto item = subtitleTrackView(draft, track);
        item.insert("externalSource", !local);
        QString title = QStringLiteral("原分集缺失");
        for (const auto& episode : draft.episodes) if (episode.id == track.episodeId) title = episode.title;
        item.insert("episodeTitle", title); result.append(item);
    }
    return result;
}
bool validateSequenceSubtitleWorkload(const ProjectDraft& draft, const EditSequenceDraft& sequence, QString* error)
{
    if (error) error->clear();
    qint64 count = 0;
    for (const auto& binding : sequence.subtitleBindings) {
        if (const auto* source = findTrack(draft, binding.trackId)) count += source->segments.size();
        if (count > 10000) {
            if (error) *error = QStringLiteral("当前剪辑关联的字幕合计超过 10000 段，请减少字幕关联后重试。");
            return false;
        }
    }
    return true;
}
bool setSequenceSubtitleBinding(const ProjectDraft& draft, EditSequenceDraft* sequence, const QString& linkId,
    const QString& trackId, qint64 sourceIn, qint64 sourceOut, qint64 startSample, QString* error)
{
    if (error) error->clear();
    const auto fail = [&](const QString& text) { if (error) *error = text; return false; };
    if (!sequence) return fail(QStringLiteral("缺少剪辑版本。"));
    const auto* track = findTrack(draft, trackId);
    const auto existing = std::find_if(sequence->subtitleBindings.cbegin(), sequence->subtitleBindings.cend(), [&](const auto& item) { return item.id == linkId; });
    const bool reused = existing != sequence->subtitleBindings.cend() && existing->trackId == trackId;
    if (!track || track->positionUnresolved || (!localTrack(*sequence, *track) && !reused))
        return fail(QStringLiteral("请选择本集同语言或当前关联原有的复用字幕轨，并确认其时间零点。"));
    qint64 end = 0;
    for (const auto& segment : track->segments) end = std::max(end, segment.endMilliseconds);
    if (sourceIn < 0 || sourceOut <= sourceIn || sourceOut > end || startSample < 0)
        return fail(QStringLiteral("字幕源范围须在该轨实际范围内，序列起点须为非负采样位置。"));
    auto changed = *sequence;
    SequenceSubtitleBinding link{linkId.isEmpty() ? QUuid::createUuid().toString(QUuid::WithoutBraces) : linkId,
        trackId, track->revisionId, sequenceTimelineDigest(*sequence), sourceIn, sourceOut, startSample};
    if (!localTrack(*sequence, *track)) link.origin = SequenceSubtitleOrigin{track->episodeId, track->language};
    auto found = std::find_if(changed.subtitleBindings.begin(), changed.subtitleBindings.end(), [&](const auto& item) { return item.id == linkId; });
    if (!linkId.isEmpty() && found == changed.subtitleBindings.end()) return fail(QStringLiteral("字幕关联已不存在。"));
    if (found == changed.subtitleBindings.end()) changed.subtitleBindings.append(link);
    else { link.visible = found->visible; link.style = found->style; *found = link; }
    if (!validateEditSequence(changed, error) || !validateSequenceLockedEdit(*sequence, changed, error)) return false;
    if (!validateSequenceSubtitleWorkload(draft, changed, error)) return false;
    *sequence = std::move(changed); return true;
}
QVariantMap sequenceSubtitleSelection(const ProjectDraft& draft, const EditSequenceDraft& sequence, qint64 firstSample, qint64 endSample)
{
    if (firstSample < 0 || endSample <= firstSample || endSample > 86400LL * 48000)
        return {{"ready", false}, {"error", QStringLiteral("字幕检查的序列范围无效。")}};
    QVariantList segments, issues; const auto digest = sequenceTimelineDigest(sequence); int stale = 0, clipped = 0, outside = 0, hidden = 0;
    QString workloadError;
    if (!validateSequenceSubtitleWorkload(draft, sequence, &workloadError)) return {{"ready", false}, {"error", workloadError}};
    const auto issue = [&](const QString& linkId, const QString& segmentId, const QString& message) {
        issues.append(QVariantMap{{"bindingId", linkId}, {"segmentId", segmentId}, {"message", message}});
    };
    QHash<QString, QList<const SequenceAudioClip*>> audioByCandidate;
    for (const auto& track : sequence.audioTracks) if (!track.muted) for (const auto& clip : track.clips)
        if (!clip.muted && !clip.dialogueId.isEmpty()) audioByCandidate[clip.candidateId].append(&clip);
    QList<QPair<qint64, qint64>> pictureRanges, merged;
    const media::FrameTime clock(sequence.frameRate);
    for (const auto& track : sequence.graphicTracks) if (track.visible) for (const auto& clip : track.clips)
        pictureRanges.append({clock.sampleAt(media::frameAtBoundary(clip.start, sequence.frameRate), 48000),
            clock.sampleAt(media::frameAtBoundary(clip.end, sequence.frameRate), 48000)});
    for (const auto& video : sequence.videoTracks) if (video.visible) for (const auto& clip : video.clips)
        pictureRanges.append({clock.sampleAt(clip.startFrame, 48000), clock.sampleAt(clip.startFrame + sequenceVideoFrameCount(clip, sequence.frameRate), 48000)});
    std::sort(pictureRanges.begin(), pictureRanges.end());
    for (const auto& range : pictureRanges) {
        if (!merged.empty() && range.first <= merged.last().second) merged.last().second = std::max(merged.last().second, range.second);
        else merged.append(range);
    }
    QSet<QString> subtitledClips;
    for (const auto& link : sequence.subtitleBindings) {
        if (!link.visible) { ++hidden; continue; }
        const auto* track = findTrack(draft, link.trackId);
        if (!track || !sequenceSubtitleOriginMatches(sequence, link, *track) || track->positionUnresolved || track->revisionId != link.trackRevisionId || link.timelineDigest != digest) {
            ++stale; issue(link.id, {}, QStringLiteral("字幕来源、修订或实际剪辑已变化；保留旧关联，重新确认前不按旧映射显示字幕。")); continue;
        }
        for (const auto& segment : track->segments) {
            if (!overlaps(segment.startMilliseconds, segment.endMilliseconds, link.sourceInMilliseconds, link.sourceOutMilliseconds)) continue;
            const auto first = link.startSample + (std::max(segment.startMilliseconds, link.sourceInMilliseconds) - link.sourceInMilliseconds) * 48;
            const auto last = link.startSample + (std::min(segment.endMilliseconds, link.sourceOutMilliseconds) - link.sourceInMilliseconds) * 48;
            if (!overlaps(first, last, firstSample, endSample)) { ++outside; continue; }
            if (segment.startMilliseconds < link.sourceInMilliseconds || segment.endMilliseconds > link.sourceOutMilliseconds
                || first < firstSample || last > endSample) ++clipped;
            auto item = subtitleSegmentView(draft, *track, segment); QStringList warnings;
            if (track->episodeId != sequence.episodeId) warnings.append(QStringLiteral("字幕来自其他分集，当前采用显式确认的源范围与序列位置。"));
            if (track->language.compare(sequence.language, Qt::CaseInsensitive) != 0)
                warnings.append(QStringLiteral("字幕语言“%1”与版本语言“%2”不同，保留原文，未自动翻译。").arg(track->language, sequence.language));
            if (item.value("status") != "reviewed") warnings.append(item.value("message").toString());
            if (!item.value("differences").toString().isEmpty()) warnings.append(item.value("differences").toString());
            bool audioIncluded = false, audioOverlap = false, audioTimingMatches = false, audioSourceDiffers = false;
            const auto source = item.value("currentSource").toMap();
            for (const auto* audio : audioByCandidate.value(segment.candidateId)) {
                const auto& clip = *audio;
                if (clip.dialogueId != segment.dialogueId
                    || clip.source.assetId != source.value("audioAssetId").toString() || clip.source.sha256 != source.value("audioSha256").toString()) continue;
                audioIncluded = true;
                const auto end = clip.startSample + sequenceAudioSampleCount(clip);
                if (overlaps(std::max(first, firstSample), std::min(last, endSample), clip.startSample, end)) {
                    audioOverlap = true; subtitledClips.insert(clip.id);
                    // 相同时长不代表同一段录音；保留裁剪差异，供用户试听核对。
                    audioSourceDiffers = audioSourceDiffers || clip.sourceSampleRate != source.value("sampleRate").toInt()
                        || clip.sourceIn != source.value("firstFrame").toLongLong() || clip.sourceOut != source.value("endFrame").toLongLong();
                }
                if (first == clip.startSample && last == end) audioTimingMatches = true;
            }
            if (!audioIncluded) warnings.append(QStringLiteral("对应录音未混入该剪辑，可能缺失、静音或被替换。"));
            else if (!audioOverlap) warnings.append(QStringLiteral("对应录音与字幕的实际序列范围不相交。"));
            else if (!audioTimingMatches) warnings.append(QStringLiteral("字幕与对应录音在实际剪辑中的起止不同，请核对裁剪和放置位置。"));
            if (audioSourceDiffers) warnings.append(QStringLiteral("剪辑所用的录音源片段与字幕对应候选的源片段不同，请试听确认内容。"));
            const auto picture = std::lower_bound(merged.cbegin(), merged.cend(), first, [](const auto& range, qint64 position) { return range.second <= position; });
            const bool pictureOverlap = picture != merged.cend() && picture->first < last;
            const bool pictureCovered = pictureOverlap && picture->first <= first && picture->second >= last;
            if (!pictureOverlap) warnings.append(QStringLiteral("此字幕范围没有可见画面片段；可能处于黑场或声音尾部。"));
            else if (!pictureCovered) warnings.append(QStringLiteral("此字幕部分范围没有可见画面，需核对画面空隙或尾部。"));
            const auto warning = warnings.join(QStringLiteral("；")); if (!warning.isEmpty()) issue(link.id, segment.id, warning);
            item.insert("bindingId", link.id); item.insert("trackId", track->id); item.insert("trackRevisionId", track->revisionId);
            item.insert("sourceEpisodeId", track->episodeId); item.insert("sourceLanguage", track->language);
            item.insert("firstSample", first); item.insert("endSample", last); item.insert("warning", warning);
            item.insert("contentOffsetSamples",(std::max(segment.startMilliseconds,link.sourceInMilliseconds)-segment.startMilliseconds)*48);
            item.insert("audioIncluded", audioIncluded); item.insert("audioOverlap", audioOverlap); item.insert("pictureOverlap", pictureOverlap);
            item.insert("audioTimingMatches", audioTimingMatches); item.insert("pictureCovered", pictureCovered);
            item.insert("audioSourceDiffers", audioSourceDiffers);
            segments.append(item);
        }
    }
    int missing = 0;
    for (const auto& clips : audioByCandidate) for (const auto* clip : clips) {
        const auto last = clip->startSample + sequenceAudioSampleCount(*clip);
        if (!subtitledClips.contains(clip->id) && overlaps(clip->startSample, last, firstSample, endSample)) {
            ++missing; issue({}, {}, QStringLiteral("选区内一条对白片段没有对应的有效字幕映射，需检查缺失或待复核关联。"));
        }
    }
    return {{"ready", true}, {"versionId", sequence.versionId}, {"revisionId", sequence.revisionId}, {"language", sequence.language},
        {"firstSample", firstSample}, {"endSample", endSample}, {"segments", segments}, {"issues", issues},
        {"staleBindings", stale}, {"hiddenBindings", hidden}, {"outsideSegments", outside}, {"clippedSegments", clipped}, {"missingDialogueSubtitles", missing}};
}
QVariantList activeSequenceSubtitles(const QVariantMap& selection, qint64 positionTicks)
{
    QVariantList active;
    if (positionTicks < selection.value("firstSample").toLongLong() * 10000000 / 48000
        || positionTicks >= selection.value("endSample").toLongLong() * 10000000 / 48000) return active;
    for (const auto& value : selection.value("segments").toList()) {
        const auto item = value.toMap();
        if (positionTicks >= item.value("firstSample").toLongLong() * 10000000 / 48000
            && positionTicks < item.value("endSample").toLongLong() * 10000000 / 48000) active.append(item);
    }
    return active;
}
} // 命名空间 sceneforge::project
