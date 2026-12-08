#include "sequencemulticam.h"
#include "sequencecliprange.h"
#include <QUuid>
#include <algorithm>
#include <stdexcept>

namespace sceneforge::project {
namespace {
bool uuid(const QString& value) { const QUuid id(value); return !id.isNull() && id.toString(QUuid::WithoutBraces) == value; }
const SequenceVideoClip* video(const EditSequenceDraft& sequence, const QString& id)
{ for (const auto& track : sequence.videoTracks) for (const auto& clip : track.clips) if (clip.id == id) return &clip; return nullptr; }
const SequenceAudioClip* audio(const EditSequenceDraft& sequence, const QString& id)
{ for (const auto& track : sequence.audioTracks) for (const auto& clip : track.clips) if (clip.id == id) return &clip; return nullptr; }
const SequenceSyncGroup* sync(const EditSequenceDraft& sequence, const QString& id)
{ for (const auto& group : sequence.syncGroups) if (group.id == id) return &group; return nullptr; }
const SequenceSyncMember* member(const SequenceSyncGroup& group, const QString& id)
{ for (const auto& item : group.members) if (item.contentId == id) return &item; return nullptr; }
bool outputExists(const EditSequenceDraft& sequence, const SequenceMulticamGroup& group)
{ return std::any_of(sequence.videoTracks.cbegin(), sequence.videoTracks.cend(), [&](const auto& track) { return track.id == group.outputTrackId; }); }
}
bool validateSequenceMulticam(const EditSequenceDraft& sequence, QSet<QString>* identities, QString* error)
{
    const auto fail = [&](const QString& text) { if (error) *error = text; return false; };
    if (!identities || sequence.multicamGroups.size() > 128) return fail(QStringLiteral("多机位组数量或校验上下文无效。"));
    QMap<QString, QSet<QString>> groups; QSet<QString> outputs;
    for (const auto& group : sequence.multicamGroups) {
        if (!uuid(group.id) || identities->contains(group.id) || group.name.trimmed().isEmpty() || group.name.size() > 200
            || group.name.contains(QChar::Null) || !uuid(group.syncGroupId) || !uuid(group.audioId) || !uuid(group.outputTrackId)
            || group.cameraIds.size() < 2 || group.cameraIds.size() > 16 || outputs.contains(group.outputTrackId))
            return fail(QStringLiteral("多机位身份、名称、输出轨或机位数量无效（支持 2–16 路）。"));
        QSet<QString> cameras;
        for (const auto& id : group.cameraIds) {
            if (!uuid(id) || id == group.audioId || cameras.contains(id)) return fail(QStringLiteral("多机位来源身份重复或无效。"));
            const auto* clip = video(sequence, id);
            if (clip && clip->multicam) return fail(QStringLiteral("机位来源不能再次引用多机位输出片段。"));
            cameras.insert(id);
        }
        identities->insert(group.id); outputs.insert(group.outputTrackId); groups.insert(group.id, cameras);
    }
    for (const auto& group : sequence.multicamGroups) {
        if ((!audio(sequence, group.audioId) && identities->contains(group.audioId))
            || (!sync(sequence, group.syncGroupId) && identities->contains(group.syncGroupId))
            || (!outputExists(sequence, group) && identities->contains(group.outputTrackId)))
            return fail(QStringLiteral("多机位关系引用的对象类型不符。"));
        for (const auto& id : group.cameraIds) if (!video(sequence, id) && identities->contains(id))
            return fail(QStringLiteral("机位身份必须引用视频片段。"));
        for (const auto& track : sequence.videoTracks) if (track.id == group.outputTrackId)
            for (const auto& clip : track.clips) if (group.cameraIds.contains(clip.id))
                return fail(QStringLiteral("多机位输出轨不能同时容纳原机位片段。"));
    }
    for (const auto& track : sequence.videoTracks) for (const auto& clip : track.clips) if (clip.multicam) {
        if (!groups.contains(clip.multicam->groupId) || !groups.value(clip.multicam->groupId).contains(clip.multicam->cameraId))
            return fail(QStringLiteral("输出片段引用了未登记的多机位组或机位。"));
    }
    // 已删除的来源／声音／输出轨保留身份，通过状态报告呈现，禁止同名对象接替。
    return true;
}
SequenceMulticamState sequenceMulticamState(const EditSequenceDraft& sequence, const SequenceMulticamGroup& group)
{
    SequenceMulticamState state;
    const auto* basis = sync(sequence, group.syncGroupId); const auto* sound = audio(sequence, group.audioId);
    if (!basis || !sound || !member(*basis, group.audioId) || !outputExists(sequence, group)) {
        state.message = QStringLiteral("多机位同步组、声音或输出轨已缺失，请恢复或重新建立关系。"); return state;
    }
    try {
        const media::FrameTime clock(sequence.frameRate);
        state.firstFrame = clock.frameAtSample(sound->startSample, 48000);
        if (clock.sampleAt(state.firstFrame, 48000) < sound->startSample) ++state.firstFrame;
        const auto soundEnd = sound->startSample + sequenceAudioSampleCount(*sound);
        state.endFrame = soundEnd == clock.sampleAt(clock.maximumFrame(), 48000) ? clock.maximumFrame() : clock.frameAtSample(soundEnd, 48000);
        const auto states = sequenceSyncStates(sequence, *basis, group.audioId);
        bool aligned = true;
        for (const auto& id : group.cameraIds + QStringList{group.audioId}) {
            const auto found = std::find_if(states.cbegin(), states.cend(), [&](const auto& value) { return value.contentId == id; });
            if (found == states.cend()) { state.sources.append({id, "missing", QStringLiteral("来源不在已确认的同步组内。"), {}}); aligned = false; }
            else { state.sources.append(*found); aligned = aligned && found->status == "aligned"; }
            if (id == group.audioId) continue;
            const auto* camera = video(sequence, id);
            if (!camera || camera->multicam) {
                state.sources.last() = {id, "missing", QStringLiteral("原机位不存在或已变为输出片段。"), {}};
                aligned = false; continue;
            }
            const auto range = sequenceClipRange(*camera, sequence.frameRate);
            state.firstFrame = std::max(state.firstFrame, range.first); state.endFrame = std::min(state.endFrame, range.last);
        }
        for (const auto& track : sequence.videoTracks) for (const auto& clip : track.clips) if (clip.multicam && clip.multicam->groupId == group.id) {
            const auto* camera = member(*basis, clip.multicam->cameraId);
            if (!camera) { state.output.append({clip.id, "reference-unavailable", QStringLiteral("输出所选机位的同步基准已不存在。"), {}}); continue; }
            auto comparison = *basis; auto outputMember = *camera; outputMember.contentId = clip.id;
            comparison.members = {*member(*basis, group.audioId), outputMember}; comparison.referenceId = group.audioId;
            state.output.append(sequenceSyncStates(sequence, comparison).last());
        }
        state.ready = aligned && state.endFrame > state.firstFrame;
        state.message = !aligned ? QStringLiteral("机位与声音存在来源失效或同步偏移，请先检查并恢复同步。")
            : state.endFrame <= state.firstFrame ? QStringLiteral("机位与声音没有共同可播放的完整帧区间。")
            : QStringLiteral("机位与声音保持已确认的相对时间；仍需实际预览核对声音和画面。");
    } catch (const std::exception&) { state.message = QStringLiteral("多机位时间超出支持精度，请检查片段范围。"); }
    return state;
}
void clearSequenceMulticam(EditSequenceDraft* sequence)
{
    sequence->multicamGroups.clear();
    for (auto& track : sequence->videoTracks) for (auto& clip : track.clips) clip.multicam.reset();
}
void pruneSequenceMulticam(EditSequenceDraft* sequence)
{
    sequence->multicamGroups.removeIf([&](const auto& group) {
        return !sync(*sequence, group.syncGroupId) || !audio(*sequence, group.audioId) || !outputExists(*sequence, group)
            || std::any_of(group.cameraIds.cbegin(), group.cameraIds.cend(), [&](const auto& id) { return !video(*sequence, id); });
    });
    for (auto& track : sequence->videoTracks) for (auto& clip : track.clips) if (clip.multicam
        && std::none_of(sequence->multicamGroups.cbegin(), sequence->multicamGroups.cend(), [&](const auto& group) { return group.id == clip.multicam->groupId; })) clip.multicam.reset();
}
void remapSequenceMulticam(EditSequenceDraft* sequence, const QMap<QString, QString>& ids)
{
    const auto remap = [&](const QString& id) { return ids.value(id, id); };
    for (auto& group : sequence->multicamGroups) {
        group.id = remap(group.id); group.syncGroupId = remap(group.syncGroupId); group.audioId = remap(group.audioId); group.outputTrackId = remap(group.outputTrackId);
        for (auto& id : group.cameraIds) id = remap(id);
    }
    for (auto& track : sequence->videoTracks) for (auto& clip : track.clips) if (clip.multicam) {
        clip.multicam->groupId = remap(clip.multicam->groupId); clip.multicam->cameraId = remap(clip.multicam->cameraId);
    }
}
} // 命名空间 sceneforge::project
