#include "sequencegroups.h"
#include "sequencesync.h"
#include "sequencemulticam.h"
#include "editsequenceformat.h"
#include "editsequencetiming.h"
#include "sequencelocks.h"
#include <QUuid>
#include <algorithm>
#include <limits>
#include <stdexcept>

namespace sceneforge::project {
namespace {
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
bool identity(const QString& value)
{ const auto uuid = QUuid::fromString(value); return !uuid.isNull() && uuid.toString(QUuid::WithoutBraces) == value; }
bool fail(QString* error, const QString& text) { if (error) *error = text; return false; }
}
QString sequenceGroupKindName(const QString& kind)
{
    if (kind == "character") return QStringLiteral("角色");
    if (kind == "scene") return QStringLiteral("场次");
    if (kind == "shot") return QStringLiteral("镜头");
    if (kind == "continuous") return QStringLiteral("连续片段");
    if (kind == "overlay") return QStringLiteral("叠加元素");
    return QStringLiteral("自定义");
}
QSet<QString> sequenceContentIds(const EditSequenceDraft& sequence)
{
    QSet<QString> ids;
    for (const auto& track : sequence.videoTracks) for (const auto& clip : track.clips) ids.insert(clip.id);
    for (const auto& track : sequence.audioTracks) for (const auto& clip : track.clips) ids.insert(clip.id);
    for (const auto& link : sequence.subtitleBindings) ids.insert(link.id);
    for (const auto& track : sequence.graphicTracks) for (const auto& clip : track.clips) ids.insert(clip.id);
    return ids;
}
bool validateSequenceGroups(const EditSequenceDraft& sequence, QSet<QString>* identities, QString* error)
{
    if (sequence.groups.size() > 2000 || !identities) return fail(error, QStringLiteral("分组数量超过 2000 或缺少校验上下文。"));
    const auto content = sequenceContentIds(sequence);
    qsizetype members = 0;
    for (const auto& group : sequence.groups) {
        if (!identity(group.id) || identities->contains(group.id) || !identity(group.unitId)
            || group.name.trimmed().isEmpty() || group.name.size() > 200 || group.name.contains(QChar::Null)
            || !QStringList{"character", "scene", "shot", "continuous", "overlay", "custom"}.contains(group.kind)
            || (!group.sourceId.isEmpty() && (!identity(group.sourceId)
                || !QStringList{"character", "scene", "shot"}.contains(group.kind))))
            return fail(error, QStringLiteral("分组身份、名称、类型或来源无效。"));
        identities->insert(group.id);
        members += group.memberIds.size();
        if (members > 20000) return fail(error, QStringLiteral("分组成员引用总数超过 20000。"));
        QSet<QString> seen;
        for (const auto& member : group.memberIds) {
            if (!content.contains(member) || seen.contains(member))
                return fail(error, QStringLiteral("分组成员重复或已不存在；不能引用轨道、标记或其他分组。"));
            seen.insert(member);
        }
    }
    return true;
}
void pruneSequenceGroups(EditSequenceDraft* sequence)
{
    const auto content = sequenceContentIds(*sequence);
    for (auto& group : sequence->groups) group.memberIds.removeIf([&](const auto& member) { return !content.contains(member); });
}
bool reuseSequenceGroup(const EditSequenceDraft& source, const QString& groupId, const EditSequenceDraft& target,
    qint64 firstFrame, EditSequenceDraft* output, QStringList* notices, QString* error)
{
    if (error) error->clear();
    if (!output || output == &source || output == &target || !notices) return fail(error, QStringLiteral("复用需要独立的预览接收对象。"));
    if (!validateEditSequence(source, error) || !validateEditSequence(target, error)) return false;
    const auto found = std::find_if(source.groups.cbegin(), source.groups.cend(), [&](const auto& group) { return group.id == groupId; });
    if (found == source.groups.cend() || found->memberIds.isEmpty()) return fail(error, QStringLiteral("所选单元已不存在或没有内容，不能复用。"));
    try {
        const media::FrameTime clock(target.frameRate);
        if (firstFrame < 0 || firstFrame >= clock.maximumFrame()) return fail(error, QStringLiteral("复用位置超出版本时间范围。"));
        auto content = source;
        const QSet<QString> members(found->memberIds.cbegin(), found->memberIds.cend());
        content.annotations.clear(); content.groups.clear(); content.productionRecords.clear();
        content.videoTransitions.removeIf([&](const auto& value) {
            return (!value.leftClipId.isEmpty() && !members.contains(value.leftClipId))
                || (!value.rightClipId.isEmpty() && !members.contains(value.rightClipId));
        });
        content.syncGroups.removeIf([&](const auto& group) {
            return std::any_of(group.members.cbegin(), group.members.cend(), [&](const auto& member) { return !members.contains(member.contentId); });
        });
        for (auto& track : content.graphicTracks) track.clips.removeIf([&](const auto& clip) { return !members.contains(clip.id); });
        content.graphicTracks.removeIf([](const auto& track) { return track.clips.isEmpty(); });
        for (auto& track : content.videoTracks) track.clips.removeIf([&](const auto& clip) { return !members.contains(clip.id); });
        for (auto& track : content.audioTracks) track.clips.removeIf([&](const auto& clip) { return !members.contains(clip.id); });
        content.videoTracks.removeIf([](const auto& track) { return track.clips.isEmpty(); });
        content.audioTracks.removeIf([](const auto& track) { return track.clips.isEmpty(); });
        content.subtitleBindings.removeIf([&](const auto& link) { return !members.contains(link.id); });
        pruneSequenceMulticam(&content);
        pruneSequenceLocks(&content);
        EditSequenceDraft converted; QStringList warnings;
        if (!planSequenceFormat(content, {target.width, target.height, target.channels, target.frameRate}, &converted, &warnings, error)) return false;
        qint64 anchor = clock.maximumFrame();
        for (const auto& track : converted.graphicTracks) for (const auto& clip : track.clips)
            anchor = std::min<qint64>(anchor, media::frameAtBoundary(clip.start, target.frameRate));
        for (const auto& track : converted.videoTracks) for (const auto& clip : track.clips) anchor = std::min(anchor, clip.startFrame);
        // 声音和字幕的分组起点取其前一帧边界，保留该帧内原有的采样偏移。
        const auto frameBefore = [&](qint64 sample) { return sample * target.frameRate.numerator / (48000LL * target.frameRate.denominator); };
        for (const auto& track : converted.audioTracks) for (const auto& clip : track.clips) anchor = std::min(anchor, frameBefore(clip.startSample));
        for (const auto& link : converted.subtitleBindings) anchor = std::min(anchor, frameBefore(link.startSample));
        const auto shift = firstFrame - anchor;
        const auto absoluteShift = shift < 0 ? -shift : shift;
        const auto sampleShiftMagnitude = (absoluteShift * target.frameRate.denominator * 48000LL + target.frameRate.numerator / 2) / target.frameRate.numerator;
        const auto sampleShift = shift < 0 ? -sampleShiftMagnitude : sampleShiftMagnitude;
        auto result = target; auto group = *found; group.id = id(); group.memberIds.clear();
        QMap<QString, QString> syncIds;
        const auto remapLock = [&](QString* identity) {
            const auto previous = *identity; *identity = id();
            syncIds.insert(previous, *identity);
            if (converted.lockedIds.contains(previous)) result.lockedIds.append(*identity);
        };
        for (auto track : converted.graphicTracks) {
            remapLock(&track.id);
            for (auto& clip : track.clips) {
                remapLock(&clip.id); clip.start = media::shiftFrameBoundary(clip.start, shift, target.frameRate);
                clip.end = media::shiftFrameBoundary(clip.end, shift, target.frameRate); group.memberIds.append(clip.id);
            }
            result.graphicTracks.append(track);
        }
        for (auto track : converted.videoTracks) {
            remapLock(&track.id);
            for (auto& clip : track.clips) {
                const auto previous = clip.startFrame; clip.startFrame += shift;
                moveSequenceVideoTiming(&clip, previous, target.frameRate);
                remapLock(&clip.id); group.memberIds.append(clip.id);
            }
            result.videoTracks.append(track);
        }
        for (auto track : converted.audioTracks) {
            remapLock(&track.id);
            if (track.automation) track.automation->offsetSamples -= sampleShift;
            for (auto& clip : track.clips) { remapLock(&clip.id); clip.startSample += sampleShift; group.memberIds.append(clip.id); }
            result.audioTracks.append(track);
        }
        for (auto link : converted.subtitleBindings) {
            if (!link.origin && (source.episodeId != target.episodeId || source.language != target.language))
                link.origin = SequenceSubtitleOrigin{source.episodeId, source.language};
            // 全零摘要表示新位置尚未确认；仅复用字幕时，原时间线摘要可能完全不变。
            link.timelineDigest = QString(64, QLatin1Char('0'));
            remapLock(&link.id); link.startSample += sampleShift; group.memberIds.append(link.id); result.subtitleBindings.append(link);
        }
        result.groups.append(group);
        for (auto transition : converted.videoTransitions) {
            transition.id = id();
            if (!transition.leftClipId.isEmpty()) transition.leftClipId = syncIds.value(transition.leftClipId);
            if (!transition.rightClipId.isEmpty()) transition.rightClipId = syncIds.value(transition.rightClipId);
            result.videoTransitions.append(transition);
        }
        if (content.videoTransitions.size() != source.videoTransitions.size())
            warnings.append(QStringLiteral("仅继承两端均在所选单元中的转场；单片段的淡入淡出可以随该片段继承。"));
        for (auto sync : converted.syncGroups) {
            const auto previousId = sync.id; sync.id = id(); syncIds.insert(previousId, sync.id);
            sync.referenceId = syncIds.value(sync.referenceId);
            for (auto& member : sync.members) member.contentId = syncIds.value(member.contentId);
            // 原基准保留；相对偏移计算会消去共同平移，仍能发现已有失步与采样量化误差。
            result.syncGroups.append(sync);
        }
        for (const auto& multicam : converted.multicamGroups) syncIds.insert(multicam.id, id());
        EditSequenceDraft remapped;
        remapped.multicamGroups = converted.multicamGroups; remapSequenceMulticam(&remapped, syncIds);
        result.multicamGroups.append(remapped.multicamGroups);
        for (auto index = target.videoTracks.size(); index < result.videoTracks.size(); ++index)
            for (auto& clip : result.videoTracks[index].clips) if (clip.multicam) {
                clip.multicam->groupId = syncIds.value(clip.multicam->groupId);
                clip.multicam->cameraId = syncIds.value(clip.multicam->cameraId);
            }
        if (content.multicamGroups.size() != source.multicamGroups.size())
            warnings.append(QStringLiteral("部分复制的多机位关系不继承；其输出片段保留为普通独立片段。"));
        if (content.syncGroups.size() != source.syncGroups.size())
            warnings.append(QStringLiteral("仅复制成员全部包含在所选单元内的同步关系；部分复制的关系未继承。"));
        if (!validateEditSequence(result, error)) return false;
        warnings.append(QStringLiteral("复制 %1 项到独立新轨道／字幕关联，保留原生入出点、开关和相对位置；不覆盖既有片段或其他版本。").arg(members.size()));
        if (source.episodeId != target.episodeId)
            warnings.append(QStringLiteral("跨分集复用保留原镜头、对白、声音和字幕来源；不会复制或改写原分集的正文与录音候选。"));
        if (source.language != target.language)
            warnings.append(QStringLiteral("来源版本语言为“%1”，目标为“%2”；保留原语言的录音和字幕，不自动翻译或替换配音，请核对后用于目标版本。")
                .arg(source.language, target.language));
        warnings.append(QStringLiteral("单元起点按目标帧边界定位；声音和字幕统一平移到最近采样，最大量化误差半个采样。"));
        if (!converted.subtitleBindings.isEmpty()) warnings.append(QStringLiteral("复制后的字幕关联仍需复核来源修订与新的剪辑映射，未自动确认。"));
        *output = std::move(result); *notices = std::move(warnings); return true;
    } catch (const std::exception&) { return fail(error, QStringLiteral("复用后的时间或规格超出支持范围，原版本保持不变。")); }
}
} // 命名空间 sceneforge::project
