#include "sequencesplice.h"
#include "sequencecliprange.h"
#include "sequencesync.h"
#include "sequencetransitionedges.h"
#include <QUuid>
#include <algorithm>
#include <stdexcept>
#include <type_traits>

namespace sceneforge::project {
namespace {
struct Splicer {
    EditSequenceDraft& sequence;
    const QSet<QString>& excluded;
    QString seed;
    QStringList& notices;
    QString identity(const QString& id) const {
        return QUuid::createUuidV5(QUuid(sequence.versionId), (sequence.revisionId + '|' + seed + '|' + id).toUtf8()).toString(QUuid::WithoutBraces);
    }
    void inherit(const QString& before, const QString& after) {
        inheritSequenceSyncMember(&sequence, before, after);
        for (auto& group : sequence.groups) if (group.memberIds.contains(before))
            group.memberIds.insert(group.memberIds.indexOf(before) + 1, after);
    }
    template<class Track> void track(Track& target, qint64 first, qint64 last, bool insert) {
        auto updated = target.clips; updated.clear(); const auto length = last - first;
        for (const auto& clip : target.clips) {
            const auto range = sequenceClipRange(clip, sequence.frameRate);
            if (excluded.contains(clip.id) || range.last <= first) { updated.append(clip); continue; }
            if (range.first >= (insert ? first : last)) {
                auto moved = clip; positionSequenceClip(&moved, range.first + (insert ? length : -length), sequence.frameRate);
                updated.append(moved); continue;
            }
            const bool left = range.first < first;
            QString lastId;
            if (left) updated.append(sliceSequenceClip(clip, {range.first, first}, sequence.frameRate));
            const auto rightFirst = insert ? first : last;
            if (range.last > rightFirst) {
                auto right = sliceSequenceClip(clip, {rightFirst, range.last}, sequence.frameRate);
                if (left) { right.id = identity(clip.id); inherit(clip.id, right.id); }
                lastId = right.id;
                positionSequenceClip(&right, insert ? last : first, sequence.frameRate); updated.append(right);
            }
            if constexpr (std::is_same_v<std::decay_t<decltype(clip)>, SequenceVideoClip>)
                remapSequenceTransitionEdges(&sequence, clip.id, left ? clip.id : QString{}, lastId, &notices);
        }
        target.clips = std::move(updated);
    }
    QList<SequenceSubtitleBinding> subtitle(const SequenceSubtitleBinding& link, qint64 first, qint64 last, bool insert) {
        const auto duration = link.sourceOutMilliseconds - link.sourceInMilliseconds;
        if (link.startSample + duration * 48 <= first) return {link};
        const auto length = last - first;
        if (link.startSample >= (insert ? first : last)) {
            auto moved = link; moved.startSample += insert ? length : -length; moved.timelineDigest = QString(64, '0'); return {moved};
        }
        const auto offset = [&](qint64 sample) {
            return std::clamp<qint64>((sample - link.startSample + 24) / 48, 0, duration);
        };
        const auto leftEnd = offset(first), rightFirst = offset(insert ? first : last);
        if (link.startSample + leftEnd * 48 != first || (!insert && link.startSample + rightFirst * 48 != last))
            notices.append(QStringLiteral("字幕关联按来源毫秒精度裁切；操作采样范围 %1–%2，来源保留边界 %3–%4 毫秒，请复核切点字幕。")
                .arg(first).arg(last).arg(link.sourceInMilliseconds + leftEnd).arg(link.sourceInMilliseconds + rightFirst));
        QList<SequenceSubtitleBinding> result;
        if (leftEnd > 0) {
            auto left = link; left.sourceOutMilliseconds = link.sourceInMilliseconds + leftEnd;
            left.timelineDigest = QString(64, '0'); result.append(left);
        }
        if (rightFirst < duration) {
            auto right = link; right.sourceInMilliseconds += rightFirst;
            right.startSample = link.startSample + rightFirst * 48 + (insert ? length : -length);
            right.timelineDigest = QString(64, '0');
            if (!result.isEmpty()) { right.id = identity(link.id); inherit(link.id, right.id); }
            result.append(right);
        }
        return result;
    }
};
}
void spliceSequenceRange(EditSequenceDraft* sequence, bool audioUnits, qint64 first, qint64 last, bool insert,
    const QStringList& scopeIds, const QSet<QString>& excludedIds, const QString& identitySeed, QStringList* notices)
{
    if (!sequence || !notices || first < 0 || last <= first) throw std::invalid_argument("涟漪区间或接收对象无效。");
    const QSet<QString> scope(scopeIds.cbegin(), scopeIds.cend()); QSet<QString> available;
    for (const auto& t : sequence->videoTracks) available.insert(t.id);
    for (const auto& t : sequence->audioTracks) available.insert(t.id);
    for (const auto& t : sequence->graphicTracks) available.insert(t.id);
    for (const auto& link : sequence->subtitleBindings) available.insert(link.id);
    if (scope.isEmpty() || scope.size() != scopeIds.size() || !(scope - available).isEmpty())
        throw std::invalid_argument("涟漪范围为空、重复或包含已不存在的轨道／字幕关联。");
    const media::FrameTime clock(sequence->frameRate);
    const auto nearest = [&](qint64 sample) {
        const auto denominator = 48000LL * sequence->frameRate.denominator;
        return (sample * sequence->frameRate.numerator + denominator / 2) / denominator;
    };
    const auto frameFirst = audioUnits ? nearest(first) : first, frameLast = audioUnits ? nearest(last) : last;
    const auto sampleFirst = audioUnits ? first : clock.sampleAt(first, 48000), sampleLast = audioUnits ? last : clock.sampleAt(last, 48000);
    Splicer edit{*sequence, excludedIds, identitySeed, *notices};
    const auto pictures = [&](auto& tracks) { for (auto& t : tracks) if (scope.contains(t.id)) {
        if (frameLast <= frameFirst) throw std::invalid_argument("该声音区间对齐后不足一帧，不能对画面轨执行涟漪操作。");
        edit.track(t, frameFirst, frameLast, insert);
    } };
    pictures(sequence->videoTracks); pictures(sequence->graphicTracks);
    for (auto& t : sequence->audioTracks) if (scope.contains(t.id)) edit.track(t, sampleFirst, sampleLast, insert);
    const auto previous = sequence->subtitleBindings; sequence->subtitleBindings.clear();
    for (const auto& link : previous) {
        if (scope.contains(link.id) && !excludedIds.contains(link.id)) sequence->subtitleBindings += edit.subtitle(link, sampleFirst, sampleLast, insert);
        else sequence->subtitleBindings.append(link);
    }
    notices->append(QStringLiteral("%1：画面区间 %2–%3 帧，声音／字幕区间 %4–%5 采样。目标及另外选中的范围共 %6 项；未选内容和绝对标记保持原位。")
        .arg(insert ? QStringLiteral("插入让位") : QStringLiteral("删除并合拢")).arg(frameFirst).arg(frameLast).arg(sampleFirst).arg(sampleLast).arg(scope.size()));
    appendSequenceTransitionNotices(*sequence, notices);
}
}
