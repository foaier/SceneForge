#include "sequenceassembly.h"
#include "sequencesync.h"
#include "sequencecliprange.h"
#include "sequencegroups.h"
#include "sequencelocks.h"
#include "sequencetransitionedges.h"
#include <QSet>
#include <QUuid>
#include <algorithm>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <variant>

namespace sceneforge::project {
namespace {
void check(bool ok, const QString& message) { if (!ok) throw std::invalid_argument(message.toUtf8().toStdString()); }
using Clip = std::variant<SequenceVideoClip, SequenceAudioClip, SequenceGraphicClip>;
struct Selection { Clip clip; QString parentId; };
std::optional<Selection> select(const EditSequenceDraft& source, const QString& id)
{
    std::optional<Selection> result;
    const auto find = [&](const auto& tracks) { for (const auto& track : tracks) for (const auto& clip : track.clips)
        if (clip.id == id) result = Selection{clip, track.id}; };
    find(source.videoTracks); find(source.audioTracks); find(source.graphicTracks); return result;
}
template<class T> auto& tracks(EditSequenceDraft& source)
{
    if constexpr (std::is_same_v<T, SequenceVideoClip>) return source.videoTracks;
    else if constexpr (std::is_same_v<T, SequenceAudioClip>) return source.audioTracks;
    else return source.graphicTracks;
}
struct Planner {
    const EditSequenceDraft& original;
    const SequenceAssemblyRequest& request;
    EditSequenceDraft result;
    QStringList notices;
    QSet<QString> changed;
    QString identityKey;
    QString placedClipId;
    Planner(const EditSequenceDraft& source, const SequenceAssemblyRequest& value) : original(source), request(value), result(source) {
        identityKey = source.revisionId + '|' + value.operation + '|' + value.sourceId + '|' + value.targetTrackId + '|' + value.targetId
            + '|' + QString::number(value.sourceOffset) + '|' + QString::number(value.length) + '|' + QString::number(value.position)
            + '|' + QString::number(value.preserveDuration) + '|' + value.rippleIds.join(',');
    }
    QString identity(const QString& previous, const QString& purpose) const {
        return QUuid::createUuidV5(QUuid(original.versionId), (identityKey + '|' + previous + '|' + purpose).toUtf8()).toString(QUuid::WithoutBraces);
    }
    void inheritGroups(const QString& previous, const QString& added) {
        inheritSequenceSyncMember(&result, previous, added);
        for (auto& group : result.groups) if (group.memberIds.contains(previous))
            group.memberIds.insert(group.memberIds.indexOf(previous) + 1, added);
    }
    template<class Track> void gap(Track& track, qint64 position, qint64 length) {
        auto updated = track.clips; updated.clear();
        for (const auto& clip : track.clips) {
            const auto range = sequenceClipRange(clip, result.frameRate);
            if (range.last <= position) { updated.append(clip); continue; }
            changed.insert(clip.id);
            if (range.first >= position) {
                auto moved = clip; positionSequenceClip(&moved, range.first + length, result.frameRate); updated.append(moved);
            } else {
                auto left = sliceSequenceClip(clip, {range.first, position}, result.frameRate);
                auto right = sliceSequenceClip(clip, {position, range.last}, result.frameRate);
                right.id = identity(clip.id, "insert-right"); inheritGroups(clip.id, right.id);
                if constexpr (std::is_same_v<std::decay_t<decltype(clip)>, SequenceVideoClip>)
                    remapSequenceTransitionEdges(&result, clip.id, clip.id, right.id, &notices);
                positionSequenceClip(&right, position + length, result.frameRate); updated.append(left); updated.append(right);
            }
        }
        track.clips = std::move(updated);
    }
    void subtitleGap(qsizetype index, qint64 position, qint64 length) {
        const auto originalLink = result.subtitleBindings[index];
        const auto duration = originalLink.sourceOutMilliseconds - originalLink.sourceInMilliseconds;
        if (originalLink.startSample + duration * 48 <= position) return;
        changed.insert(originalLink.id);
        if (originalLink.startSample >= position) {
            result.subtitleBindings[index].startSample += length;
            result.subtitleBindings[index].timelineDigest = QString(64, '0'); return;
        }
        // 字幕来源精度为毫秒；切点对齐到最近来源毫秒，并保留两侧原来的映射。
        const auto offset = (position - originalLink.startSample + 24) / 48;
        const auto aligned = originalLink.startSample + offset * 48;
        if (aligned != position) notices.append(QStringLiteral("字幕切点从采样 %1 对齐到 %2（来源精度为毫秒）；请核对切点附近字幕。").arg(position).arg(aligned));
        if (offset >= duration) return;
        if (offset == 0) {
            result.subtitleBindings[index].startSample += length;
            result.subtitleBindings[index].timelineDigest = QString(64, '0'); return;
        }
        auto& left = result.subtitleBindings[index]; left.sourceOutMilliseconds = originalLink.sourceInMilliseconds + offset;
        left.timelineDigest = QString(64, '0');
        auto right = originalLink; right.id = identity(originalLink.id, "subtitle-right");
        right.sourceInMilliseconds += offset; right.startSample = aligned + length; right.timelineDigest = QString(64, '0');
        inheritGroups(originalLink.id, right.id); result.subtitleBindings.append(right);
    }
    void openGap(bool audio, qint64 position, qint64 length) {
        QSet<QString> selected(request.rippleIds.cbegin(), request.rippleIds.cend()), available;
        check(selected.size() == request.rippleIds.size() && !selected.contains(request.targetTrackId), QStringLiteral("让位范围重复或重复包含目标轨道。"));
        for (const auto& track : result.videoTracks) available.insert(track.id);
        for (const auto& track : result.audioTracks) available.insert(track.id);
        for (const auto& track : result.graphicTracks) available.insert(track.id);
        for (const auto& link : result.subtitleBindings) available.insert(link.id);
        check((selected - available).isEmpty(), QStringLiteral("让位轨道或字幕关联已不存在，请重新读取。"));
        selected.insert(request.targetTrackId);
        const media::FrameTime clock(result.frameRate);
        const auto nearestFrame = [&](qint64 samples) {
            const qint64 denominator = 48000LL * result.frameRate.denominator;
            return (samples * result.frameRate.numerator + denominator / 2) / denominator;
        };
        const qint64 frame = audio ? nearestFrame(position) : position;
        const qint64 frames = audio ? nearestFrame(length) : length;
        const qint64 sample = audio ? position : clock.sampleAt(position, 48000);
        const qint64 samples = audio ? length : clock.sampleAt(position + length, 48000) - sample;
        for (auto& track : result.videoTracks) if (selected.contains(track.id)) {
            check(frames > 0, QStringLiteral("所选声音长度不足一帧，不能让画面轨让位；请调整区间或取消该轨道。")); gap(track, frame, frames);
        }
        for (auto& track : result.graphicTracks) if (selected.contains(track.id)) {
            check(frames > 0, QStringLiteral("所选声音长度不足一帧，不能让图形轨让位；请调整区间或取消该轨道。")); gap(track, frame, frames);
        }
        for (auto& track : result.audioTracks) if (selected.contains(track.id)) gap(track, sample, samples);
        const auto subtitleCount = result.subtitleBindings.size();
        for (qsizetype index = 0; index < subtitleCount; ++index)
            if (selected.contains(result.subtitleBindings[index].id)) subtitleGap(index, sample, samples);
        notices.append(QStringLiteral("让位范围包含目标轨道及另外 %1 项。画面切点 %2 帧、后移 %3 帧；声音／字幕切点 %4 采样、后移 %5 采样。")
            .arg(request.rippleIds.size()).arg(frame).arg(frames).arg(sample).arg(samples));
        notices.append(QStringLiteral("不同媒体按各自精度对齐，未选中的轨道和时间标记保持原位；请核对跨轨时间关系。涉及锁定内容时整次拒绝。"));
    }
    template<class Track> void overwrite(Track& track, SequenceClipRange range) {
        auto updated = track.clips; updated.clear();
        for (const auto& clip : track.clips) {
            const auto before = sequenceClipRange(clip, result.frameRate);
            if (before.last <= range.first || before.first >= range.last) { updated.append(clip); continue; }
            changed.insert(clip.id); const bool left = before.first < range.first;
            QString lastId;
            if (left) updated.append(sliceSequenceClip(clip, {before.first, range.first}, result.frameRate));
            if (before.last > range.last) {
                auto right = sliceSequenceClip(clip, {range.last, before.last}, result.frameRate);
                if (left) { right.id = identity(clip.id, "overwrite-right"); inheritGroups(clip.id, right.id); }
                lastId = right.id;
                updated.append(right);
            }
            if constexpr (std::is_same_v<std::decay_t<decltype(clip)>, SequenceVideoClip>)
                remapSequenceTransitionEdges(&result, clip.id, left ? clip.id : QString{}, lastId, &notices);
        }
        track.clips = std::move(updated);
    }
    template<class T> void apply(const T& source, const QString& sourceTrack) {
        const auto findTrack = [&]() {
            auto& targetTracks = tracks<T>(result);
            const auto found = std::find_if(targetTracks.begin(), targetTracks.end(), [&](const auto& track) { return track.id == request.targetTrackId; });
            check(found != targetTracks.end(), QStringLiteral("目标轨道已不存在或内容类型不匹配。")); return found;
        };
        auto target = findTrack(); const auto sourceRange = sequenceClipRange(source, result.frameRate);
        check(request.sourceOffset >= 0 && request.length > 0 && request.sourceOffset < sourceRange.last - sourceRange.first
            && request.length <= sourceRange.last - sourceRange.first - request.sourceOffset, QStringLiteral("来源选区超出当前片段的播放范围。"));
        qint64 position = request.position, length = request.length;
        if (request.operation == "replace") {
            const auto found = std::find_if(target->clips.cbegin(), target->clips.cend(), [&](const auto& clip) { return clip.id == request.targetId; });
            check(found != target->clips.cend() && found->id != source.id, QStringLiteral("请选择同类型的另一个目标片段。"));
            const auto range = sequenceClipRange(*found, result.frameRate); position = range.first;
            if (request.preserveDuration) {
                length = range.last - range.first;
                check(length <= request.length, QStringLiteral("来源选区短于目标时长；请扩大选区或选择使用来源时长。不会自动变速或补帧。"));
            }
        }
        constexpr bool audio = std::is_same_v<T, SequenceAudioClip>;
        const media::FrameTime clock(result.frameRate);
        const auto maximum = audio ? clock.sampleAt(clock.maximumFrame(), 48000) : clock.maximumFrame();
        check(position >= 0 && length <= maximum && position <= maximum - length, QStringLiteral("放入位置或结束位置超出版本时间范围。"));
        auto copy = copySequenceClipRange(source, {sourceRange.first + request.sourceOffset, sourceRange.first + request.sourceOffset + length}, position, result.frameRate);
        copy.id = request.operation == "replace" ? request.targetId : identity(source.id, "placed-copy");
        placedClipId = copy.id;
        if (request.operation == "insert") { openGap(audio, position, length); target = findTrack(); }
        if (request.operation == "overwrite") overwrite(*target, {position, position + length});
        if (request.operation == "replace") {
            for (auto& clip : target->clips) if (clip.id == request.targetId) { changed.insert(clip.id); clip = copy; break; }
            notices.append(request.preserveDuration ? QStringLiteral("替换保留目标当前时长；来源选区较长时仅取开头对应长度。")
                : QStringLiteral("替换使用来源选区时长，后续片段保持原位；新增空隙、声音重叠或画面碰撞须在预览中核对。"));
            notices.append(QStringLiteral("目标片段身份与分组保留，内容、样式及来源改为所选片段；其他版本独立保留。"));
        } else {
            target->clips.append(copy);
            if constexpr (std::is_same_v<T, SequenceVideoClip>) {
                // 只复制仍在所选区间内的单侧淡入淡出；段间转场不能隐式连接到原片段。
                for (auto value : original.videoTransitions) {
                    const bool fadeIn = value.leftClipId.isEmpty() && value.rightClipId == source.id && request.sourceOffset == 0;
                    const bool fadeOut = value.rightClipId.isEmpty() && value.leftClipId == source.id
                        && request.sourceOffset + length == sourceRange.last - sourceRange.first;
                    if (!fadeIn && !fadeOut) continue;
                    value.id = identity(value.id, "copied-fade");
                    if (fadeIn) value.rightClipId = copy.id; else value.leftClipId = copy.id;
                    result.videoTransitions.append(value);
                }
            }
            if (original.lockedIds.contains(source.id) || original.lockedIds.contains(sourceTrack)) result.lockedIds.append(copy.id);
            notices.append(QStringLiteral("放入独立副本，不加入原片段的分组；原件不改，复制锁定内容时新副本也保持锁定。"));
        }
        if (request.operation == "overwrite") notices.append(QStringLiteral("覆盖只替换目标轨道的选定区间，区间外内容保留原位置；被截成两段的余段继承原分组。"));
        if (audio && request.operation != "overwrite") notices.append(QStringLiteral("声音轨允许叠放；重叠范围会共同混音，请试听核对。"));
        notices.prepend(QStringLiteral("目标轨道“%1”：%2 至 %3（出点不含），单位为%4。")
            .arg(target->name).arg(position).arg(position + length).arg(audio ? QStringLiteral("48 kHz 序列采样") : QStringLiteral("序列帧")));
    }
};
}
bool planSequenceAssembly(const EditSequenceDraft& source, const SequenceAssemblyRequest& request,
    SequenceAssemblyPlan* output, QString* error)
{
    if (error) error->clear();
    if (!output || &output->sequence == &source || !validateEditSequence(source, error)) return false;
    try {
        check(QStringList{"copy", "insert", "overwrite", "replace"}.contains(request.operation), QStringLiteral("片段组装操作无效。"));
        check(request.operation == "replace" ? !request.targetId.isEmpty() && request.position == 0
            : request.targetId.isEmpty() && !request.preserveDuration, QStringLiteral("替换目标或位置参数与当前操作不匹配。"));
        check(request.operation == "insert" || request.rippleIds.isEmpty(), QStringLiteral("只有插入操作可以选择同时让位的轨道。"));
        const auto selected = select(source, request.sourceId); check(selected.has_value(), QStringLiteral("来源片段已不存在，请重新选择。"));
        Planner plan(source, request);
        std::visit([&](const auto& clip) { plan.apply(clip, selected->parentId); }, selected->clip);
        pruneSequenceGroups(&plan.result);
        if (!validateSequenceLockedEdit(source, plan.result, error) || !validateEditSequence(plan.result, error)) return false;
        for (const auto& group : source.groups)
            if (std::any_of(group.memberIds.cbegin(), group.memberIds.cend(), [&](const auto& id) { return plan.changed.contains(id); }))
                plan.notices.append(QStringLiteral("影响当前版本分组“%1”，请核对剩余成员和来源关系。").arg(group.name));
        if (!source.subtitleBindings.isEmpty()) plan.notices.append(QStringLiteral("剪辑变化后请复核字幕映射；本次没有自动确认字幕。"));
        appendSequenceSyncNotices(source, plan.result, &plan.notices);
        appendSequenceTransitionNotices(plan.result, &plan.notices);
        *output = {std::move(plan.result), std::move(plan.notices), std::move(plan.placedClipId)}; return true;
    } catch (const std::exception& failure) { if (error) *error = QString::fromUtf8(failure.what()); return false; }
}
}
