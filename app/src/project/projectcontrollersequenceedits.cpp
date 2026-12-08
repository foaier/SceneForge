#include "projectcontroller.h"
#include "editsequencecodec.h"
#include "editsequencetiming.h"
#include "sequencegroups.h"
#include <QJsonDocument>
#include <QUuid>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace sceneforge::project {
namespace {
bool sequenceFrom(const QVariantMap& baseline, EditSequenceDraft* output)
{ return decodeEditSequence(QJsonDocument(QJsonObject::fromVariantMap(baseline.value("sequence").toMap())).toJson(), output, nullptr); }
bool integer(const QVariant& value, qint64* output)
{
    bool ok = false; const auto number = value.toDouble(&ok);
    if (!ok || !std::isfinite(number) || number < 0 || number > 86400LL * 192000 || std::floor(number) != number || value.metaType().id() == QMetaType::Bool) return false;
    *output = qint64(number); return true;
}
}
bool ProjectController::renameEditSequence(const QVariantMap& baseline, const QString& name)
{
    EditSequenceDraft sequence;
    if (!sequenceFrom(baseline, &sequence)) { setError(QStringLiteral("请先选择有效剪辑版本。")); return false; }
    sequence.name = name.trimmed(); return commitEditSequence(baseline, sequence, QStringLiteral("剪辑版本已重命名。"));
}
bool ProjectController::addEditSequenceTrack(const QVariantMap& baseline, const QString& type, const QString& name)
{
    EditSequenceDraft sequence;
    if (!sequenceFrom(baseline, &sequence)) { setError(QStringLiteral("请先选择有效剪辑版本。")); return false; }
    const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (type == "video") sequence.videoTracks.append({id, name.trimmed(), true, {}});
    else if (type == "audio") sequence.audioTracks.append({id, name.trimmed(), false, {}});
    else if (type == "graphic") sequence.graphicTracks.append({id, name.trimmed(), true, {}});
    else { setError(QStringLiteral("轨道类型无效。")); return false; }
    return commitEditSequence(baseline, sequence, QStringLiteral("轨道已添加。"));
}
bool ProjectController::changeEditSequenceTrack(const QVariantMap& baseline, const QString& trackId, const QString& name, bool enabled, int direction)
{
    EditSequenceDraft sequence;
    if (!sequenceFrom(baseline, &sequence) || direction < -1 || direction > 1) { setError(QStringLiteral("剪辑版本或轨道移动方向无效。")); return false; }
    const auto update = [&](auto& tracks) {
        for (qsizetype i = 0; i < tracks.size(); ++i) if (tracks[i].id == trackId) {
            tracks[i].name = name.trimmed();
            if constexpr (requires { tracks[i].visible; }) tracks[i].visible = enabled;
            else tracks[i].muted = !enabled;
            const auto target = i + direction;
            if (target < 0 || target >= tracks.size()) return false;
            if (direction) tracks.move(i, target);
            return true;
        }
        return false;
    };
    if (!update(sequence.videoTracks) && !update(sequence.audioTracks) && !update(sequence.graphicTracks)) { setError(QStringLiteral("轨道不存在或已到达排序边界。")); return false; }
    return commitEditSequence(baseline, sequence, QStringLiteral("轨道名称、开关与顺序已保存。"));
}
bool ProjectController::removeEditSequenceTrack(const QVariantMap& baseline, const QString& trackId, bool confirmed)
{
    EditSequenceDraft sequence;
    if (!confirmed || !sequenceFrom(baseline, &sequence)) { setError(QStringLiteral("请确认移除轨道及其中的片段关系。")); return false; }
    const auto removed = sequence.videoTracks.removeIf([&](const auto& t) { return t.id == trackId; })
        + sequence.audioTracks.removeIf([&](const auto& t) { return t.id == trackId; })
        + sequence.graphicTracks.removeIf([&](const auto& t) { return t.id == trackId; });
    if (removed != 1) { setError(QStringLiteral("目标轨道已不存在。")); return false; }
    pruneSequenceGroups(&sequence);
    return commitEditSequence(baseline, sequence, QStringLiteral("轨道已移除，素材原件和其他版本仍保留。"));
}
bool ProjectController::changeEditSequenceClip(const QVariantMap& baseline, const QString& clipId, const QVariantMap& changes)
{
    EditSequenceDraft sequence;
    if (!sequenceFrom(baseline, &sequence)) { setError(QStringLiteral("请先选择有效剪辑版本。")); return false; }
    for (const auto& track : sequence.videoTracks) for (const auto& clip : track.clips) if (clip.id == clipId && clip.retime
        && ((changes.contains("sourceIn") && changes["sourceIn"].toLongLong() != clip.sourceIn)
            || (changes.contains("sourceOut") && changes["sourceOut"].toLongLong() != clip.sourceOut))) {
        setError(QStringLiteral("此画面已变速、倒放或定格，请在对应窗口修改原素材入出点；精细裁剪可保留当前取样关系。")); return false;
    }
    const auto apply = [&](auto& clip) {
        const auto previous = clip;
        const bool sourceChanged = (changes.contains("sourceIn") && changes.value("sourceIn").toLongLong() != clip.sourceIn)
            || (changes.contains("sourceOut") && changes.value("sourceOut").toLongLong() != clip.sourceOut);
        if (changes.contains("resetWindow") && changes.value("resetWindow").metaType().id() != QMetaType::Bool) return false;
        if (sourceChanged && clip.window) {
            if (!changes.value("resetWindow").toBool()) return false;
            clip.window.reset();
        }
        if constexpr (requires { clip.timelineFrames; }) {
            // 修改素材裁剪后重新计算正常速度长度；移动片段不改变既有边界对齐。
            if (sourceChanged) {
                clip.timelineFrames = 0; clip.timing.reset();
            }
        }
        for (auto it = changes.cbegin(); it != changes.cend(); ++it) {
            qint64 number = 0;
            if (it.key() == "resetWindow") continue;
            if (it.key() == "sourceIn" || it.key() == "sourceOut" || it.key() == "start") {
                if (!integer(it.value(), &number)) return false;
                if (it.key() == "sourceIn") clip.sourceIn = number;
                else if (it.key() == "sourceOut") clip.sourceOut = number;
                else if constexpr (requires { clip.startFrame; }) clip.startFrame = number;
                else clip.startSample = number;
            } else if constexpr (requires { clip.gainDb; }) {
                if (it.key() == "gainDb") { bool ok; const auto gain = it.value().toDouble(&ok); if (!ok) return false; clip.gainDb = gain; }
                else if (it.key() == "muted" && it.value().metaType().id() == QMetaType::Bool) clip.muted = it.value().toBool();
                else return false;
            } else return false;
        }
        if constexpr (requires { clip.timing; }) {
            try { moveSequenceVideoTiming(&clip, previous.startFrame, sequence.frameRate); }
            catch (const std::exception&) { return false; }
        }
        return true;
    };
    bool found = false, valid = false;
    for (auto& track : sequence.videoTracks) for (auto& clip : track.clips) if (clip.id == clipId) { found = true; valid = apply(clip); }
    for (auto& track : sequence.audioTracks) for (auto& clip : track.clips) if (clip.id == clipId) { found = true; valid = apply(clip); }
    if (!found || !valid) { setError(QStringLiteral("片段已不存在，或输入含无效时间/未知字段；旧片段保持不变。")); return false; }
    return commitEditSequence(baseline, sequence, QStringLiteral("片段入出点、位置和声音设置已保存。"));
}
bool ProjectController::removeEditSequenceClip(const QVariantMap& baseline, const QString& clipId, bool confirmed)
{
    EditSequenceDraft sequence;
    if (!confirmed || !sequenceFrom(baseline, &sequence)) { setError(QStringLiteral("请确认移除该片段关系。")); return false; }
    qsizetype count = 0;
    for (auto& track : sequence.videoTracks) count += track.clips.removeIf([&](const auto& c) { return c.id == clipId; });
    for (auto& track : sequence.audioTracks) count += track.clips.removeIf([&](const auto& c) { return c.id == clipId; });
    for (auto& track : sequence.graphicTracks) count += track.clips.removeIf([&](const auto& c) { return c.id == clipId; });
    if (count != 1) { setError(QStringLiteral("片段已不存在。")); return false; }
    pruneSequenceGroups(&sequence);
    return commitEditSequence(baseline, sequence, QStringLiteral("片段已移除，素材原件、录音候选和其他版本仍保留。"));
}
} // 命名空间 sceneforge::project
