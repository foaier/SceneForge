#include "sequencemulticamview.h"
#include "../project/sequencemulticam.h"
#include <algorithm>

namespace sceneforge::media {
bool resolveSequenceMulticamView(const project::EditSequenceDraft& sequence, const QString& groupId,
    SequenceMulticamView* output, QString* error)
{
    if (error) error->clear();
    const auto fail = [&](const QString& text) { if (error) *error = text; return false; };
    if (!output || !project::validateEditSequence(sequence, error)) return false;
    const auto group = std::find_if(sequence.multicamGroups.cbegin(), sequence.multicamGroups.cend(),
        [&](const auto& value) { return value.id == groupId; });
    if (group == sequence.multicamGroups.cend()) return fail(QStringLiteral("多机位组已不存在，请重新打开预览。"));
    const auto state = project::sequenceMulticamState(sequence, *group);
    if (!state.ready) return fail(state.message);
    SequenceMulticamView view{group->id, group->name, group->audioId, group->outputTrackId,
        group->cameraIds, state.firstFrame, state.endFrame};
    const int count = int(view.cameraIds.size()) + 1;
    view.columns = 1;
    while (view.columns * view.columns < count) ++view.columns;
    view.rows = (count + view.columns - 1) / view.columns;
    *output = std::move(view); return true;
}
QRect sequenceMulticamTile(const SequenceMulticamView& view, QSize size, int index)
{
    if (view.columns < 1 || view.rows < 1 || index < 0 || index > view.cameraIds.size()
        || size.width() < view.columns || size.height() < view.rows) return {};
    const int width = size.width() / view.columns, height = size.height() / view.rows;
    return {index % view.columns * width, index / view.columns * height, width, height};
}
bool validSequenceMulticamDisplay(const project::EditSequenceDraft& sequence, const SequenceMulticamView& view, QSize displaySize)
{
    const auto tile = sequenceMulticamTile(view, displaySize, 0);
    if (tile.isEmpty()) return false;
    if (!QSize(sequence.width, sequence.height).scaled(tile.size(), Qt::KeepAspectRatio).isEmpty()) return true;
    for (const auto& track : sequence.videoTracks) for (const auto& clip : track.clips)
        if (track.id == view.outputTrackId || view.cameraIds.contains(clip.id)) {
            for (const auto& effect : clip.effects) if (effect.enabled) return false;
            if (track.id == view.outputTrackId) for (const auto& transition : sequence.videoTransitions)
                if (transition.enabled && (transition.leftClipId == clip.id || transition.rightClipId == clip.id)) return false;
        }
    return true;
}
bool isolateSequenceMulticamAudio(SequenceRenderSnapshot* snapshot, const QString& groupId,
    qint64 firstSample, qint64 endSample, QString* error)
{
    if (error) error->clear();
    SequenceMulticamView view;
    if (!snapshot || !resolveSequenceMulticamView(snapshot->sequence, groupId, &view, error)) return false;
    const FrameTime clock(snapshot->sequence.frameRate);
    if (firstSample < clock.sampleAt(view.firstFrame, 48000) || endSample > clock.sampleAt(view.endFrame, 48000) || endSample <= firstSample) {
        if (error) *error = QStringLiteral("同步试听超出机位与声音的共同区间。");
        return false;
    }
    auto result = *snapshot;
    for (auto& track : result.sequence.audioTracks) {
        track.muted = false;
        for (auto& clip : track.clips) clip.muted = clip.id != view.audioId;
    }
    result.duckedClipIds.clear();
    if (!validateSequenceRenderSnapshot(result, error)) return false;
    *snapshot = std::move(result); return true;
}
} // 命名空间 sceneforge::media
