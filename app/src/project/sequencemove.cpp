#include "sequencemove.h"
#include "editsequencetiming.h"
#include "sequencelocks.h"
#include "sequencesync.h"
#include <QHash>
#include <QSet>
#include <stdexcept>

namespace sceneforge::project {
namespace {
QString position(const SequenceVideoClip& clip, media::FrameRate)
{ return QStringLiteral("第 %1 帧").arg(clip.startFrame); }
QString position(const SequenceAudioClip& clip, media::FrameRate)
{ return QStringLiteral("第 %1 采样（48 kHz）").arg(clip.startSample); }
QString position(const SequenceSubtitleBinding& clip, media::FrameRate)
{ return QStringLiteral("第 %1 采样（48 kHz）").arg(clip.startSample); }
QString position(const SequenceGraphicClip& clip, media::FrameRate rate)
{
    return QStringLiteral("%1/%2 秒（第 %3 帧）").arg(clip.start.numerator).arg(clip.start.denominator)
        .arg(media::frameAtBoundary(clip.start, rate));
}
bool fail(QString* error, const QString& message) { if (error) *error = message; return false; }
}
QList<SequenceMoveItem> sequenceMoveItems(const EditSequenceDraft& sequence)
{
    QList<SequenceMoveItem> result;
    const QSet<QString> locks(sequence.lockedIds.cbegin(), sequence.lockedIds.cend());
    const auto tracks = [&](const auto& values, const QString& kind, const QString& label) {
        for (const auto& track : values) for (qsizetype i = 0; i < track.clips.size(); ++i) {
            const auto& clip = track.clips[i]; QString name;
            if constexpr (requires { clip.name; }) name = clip.name;
            else name = QStringLiteral("片段 %1").arg(i + 1);
            result.append({clip.id, track.id, label + " · " + track.name + " / " + name, kind,
                position(clip, sequence.frameRate), locks.contains(clip.id) || locks.contains(track.id)});
        }
    };
    tracks(sequence.videoTracks, "video", QStringLiteral("画面"));
    tracks(sequence.audioTracks, "audio", QStringLiteral("声音"));
    tracks(sequence.graphicTracks, "graphic", QStringLiteral("图形"));
    for (qsizetype i = 0; i < sequence.subtitleBindings.size(); ++i) {
        const auto& clip = sequence.subtitleBindings[i];
        result.append({clip.id, {}, QStringLiteral("字幕关联 %1").arg(i + 1), "subtitle",
            position(clip, sequence.frameRate), locks.contains(clip.id)});
    }
    return result;
}
bool planSequenceMove(const EditSequenceDraft& sequence, const QStringList& ids, qint64 deltaFrames,
    SequenceMovePlan* output, QString* error)
{
    if (error) error->clear();
    if (!output || !validateEditSequence(sequence, error)) return false;
    try {
        const media::FrameTime clock(sequence.frameRate);
        if (deltaFrames == 0 || deltaFrames < -clock.maximumFrame() || deltaFrames > clock.maximumFrame())
            return fail(error, QStringLiteral("请输入非零整数帧位移，绝对值不能超过 24 小时。"));
        QSet<QString> selected(ids.cbegin(), ids.cend());
        const auto items = sequenceMoveItems(sequence);
        QSet<QString> available; for (const auto& item : items) available.insert(item.id);
        if (selected.isEmpty() || selected.size() != ids.size() || !(selected - available).isEmpty())
            return fail(error, QStringLiteral("请选择不重复且仍存在的片段或字幕关联。"));
        const qint64 samples = clock.sampleAt(deltaFrames < 0 ? -deltaFrames : deltaFrames, sequence.sampleRate)
            * (deltaFrames < 0 ? -1 : 1);
        SequenceMovePlan plan; plan.sequence = sequence;
        QSet<QString> blocked;
        for (const auto& group : sequence.syncGroups) if (group.linked) {
            bool included = false, unavailable = false;
            for (const auto& member : group.members) {
                included = included || selected.contains(member.contentId);
                unavailable = unavailable || !available.contains(member.contentId);
                for (const auto& item : items) if (item.id == member.contentId && item.locked) unavailable = true;
            }
            if (!included) continue;
            for (const auto& member : group.members) if (available.contains(member.contentId)) {
                selected.insert(member.contentId);
                if (unavailable) blocked.insert(member.contentId);
            }
            plan.notices.append(unavailable
                ? QStringLiteral("同步组“%1”存在锁定或缺失成员，整组保持原位。").arg(group.name)
                : QStringLiteral("同步组“%1”已展开，移动全部 %2 个成员。").arg(group.name).arg(group.members.size()));
        }
        QSet<QString> moving;
        for (const auto& item : items) if (selected.contains(item.id)) {
            const bool skip = item.locked || blocked.contains(item.id);
            if (skip) ++plan.skipped;
            else { moving.insert(item.id); ++plan.moved; }
            plan.changes.append({item.id, item.label, item.position, item.position, skip});
        }
        for (auto& track : plan.sequence.videoTracks) for (auto& clip : track.clips) if (moving.contains(clip.id)) {
            const auto before = clip.startFrame; clip.startFrame += deltaFrames;
            moveSequenceVideoTiming(&clip, before, sequence.frameRate);
        }
        for (auto& track : plan.sequence.audioTracks) for (auto& clip : track.clips)
            if (moving.contains(clip.id)) clip.startSample += samples;
        for (auto& track : plan.sequence.graphicTracks) for (auto& clip : track.clips) if (moving.contains(clip.id)) {
            clip.start = media::shiftFrameBoundary(clip.start, deltaFrames, sequence.frameRate);
            clip.end = media::shiftFrameBoundary(clip.end, deltaFrames, sequence.frameRate);
        }
        for (auto& clip : plan.sequence.subtitleBindings) if (moving.contains(clip.id)) {
            clip.startSample += samples;
            // 仅移字幕时音画摘要可能不变，仍必须显式废止旧位置的确认。
            clip.timelineDigest = QString(64, QLatin1Char('0'));
        }
        if (!validateEditSequence(plan.sequence, error) || !validateSequenceLockedEdit(sequence, plan.sequence, error)) return false;
        QHash<QString, QString> after;
        for (const auto& item : sequenceMoveItems(plan.sequence)) after.insert(item.id, item.position);
        for (auto& change : plan.changes) change.after = after.value(change.id);
        plan.notices.append(QStringLiteral("移动 %1 项，因锁定或同步组保护跳过 %2 项，其余 %3 项保持原位。")
            .arg(plan.moved).arg(plan.skipped).arg(items.size() - selected.size()));
        plan.notices.append(QStringLiteral("位移 %1 帧（版本帧率 %2/%3）；声音和字幕统一平移 %4 个采样，单次量化误差最多半个采样。")
            .arg(deltaFrames).arg(sequence.frameRate.numerator).arg(sequence.frameRate.denominator).arg(samples));
        plan.notices.append(QStringLiteral("未选中或锁定内容与移动内容的时间关系可能改变；时间标记不跟随移动。请检查本次选择范围。"));
        if (plan.moved && !sequence.subtitleBindings.isEmpty())
            plan.notices.append(QStringLiteral("移动的字幕关联需要重新确认映射；音画或图形位置变化也可能使其他字幕的原映射失效，请在字幕关联中复核。"));
        for (const auto& group : sequence.groups) {
            qsizetype count = 0; for (const auto& member : group.memberIds) count += moving.contains(member) ? 1 : 0;
            if (count) plan.notices.append(QStringLiteral("分组“%1”：移动 %2/%3 个成员；分组保留，其他版本中的独立副本不随本次修改。")
                .arg(group.name).arg(count).arg(group.memberIds.size()));
        }
        appendSequenceSyncNotices(sequence, plan.sequence, &plan.notices);
        *output = std::move(plan); return true;
    } catch (const std::exception&) { return fail(error, QStringLiteral("移动后的精确时间超出支持范围，未应用任何变更。")); }
}
}
