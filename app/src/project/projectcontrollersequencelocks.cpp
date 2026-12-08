#include "projectcontroller.h"
#include "sequencelocks.h"

namespace sceneforge::project {
namespace {
const EditSequenceDraft* selected(const ProjectDraft& draft, const QVariantMap& baseline)
{
    const auto id = baseline["sequence"].toMap()["versionId"].toString();
    for (const auto& sequence : draft.editSequences) if (sequence.versionId == id) return &sequence;
    return nullptr;
}
QVariantList rows(const EditSequenceDraft& sequence)
{
    QVariantList result;
    const auto row = [&](const QString& id, const QString& parent, const QString& title, const QString& type) {
        result.append(QVariantMap{{"id", id}, {"parentId", parent}, {"label", title}, {"kind", type},
            {"locked", sequence.lockedIds.contains(id)}, {"inherited", sequence.lockedIds.contains(parent)}});
    };
    const auto tracks = [&](const auto& values, const QString& type) {
        for (const auto& track : values) {
            row(track.id, {}, type + QStringLiteral("轨 · ") + track.name, "track");
            for (qsizetype i = 0; i < track.clips.size(); ++i) {
                const auto& clip = track.clips[i]; QString label;
                if constexpr (requires { clip.name; }) label = clip.name;
                else label = QStringLiteral("片段 %1").arg(i + 1);
                row(clip.id, track.id, track.name + QStringLiteral(" / ") + label, "clip");
            }
        }
    };
    tracks(sequence.videoTracks, QStringLiteral("画面"));
    tracks(sequence.audioTracks, QStringLiteral("声音"));
    tracks(sequence.graphicTracks, QStringLiteral("图形"));
    for (qsizetype i = 0; i < sequence.subtitleBindings.size(); ++i)
        row(sequence.subtitleBindings[i].id, {}, QStringLiteral("字幕关联 %1").arg(i + 1), "subtitle");
    return result;
}
}
QVariantMap ProjectController::editSequenceLocks(const QVariantMap& baseline) const
{
    ProjectInfo info; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline, &info, &draft, &error)) return {{"ready", false}, {"error", error}};
    const auto* sequence = selected(draft, baseline);
    if (!sequence) return {{"ready", false}, {"error", QStringLiteral("请先选择剪辑版本。")}};
    return {{"ready", true}, {"items", rows(*sequence)}, {"lockedCount", sequence->lockedIds.size()}};
}
bool ProjectController::setEditSequenceLocked(const QVariantMap& baseline, const QString& contentId, bool locked)
{
    ProjectInfo info; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline, &info, &draft, &error)) { setError(error); return false; }
    const auto* sequence = selected(draft, baseline);
    if (!sequence) { setError(QStringLiteral("请先选择剪辑版本。")); return false; }
    bool found = false;
    for (const auto& item : rows(*sequence)) if (item.toMap()["id"].toString() == contentId) found = true;
    if (!found) { setError(QStringLiteral("锁定对象已不存在，请重新读取。")); return false; }
    auto candidate = *sequence;
    if (locked && !candidate.lockedIds.contains(contentId)) candidate.lockedIds.append(contentId);
    if (!locked) candidate.lockedIds.removeAll(contentId);
    return commitEditSequence(baseline, candidate, locked
        ? QStringLiteral("当前版本的对象已锁定，修改保护可从历史撤销。")
        : QStringLiteral("已解除该对象自身的锁定；所属轨道仍锁定时，内容继续受到保护。"));
}
}
