#include "projectcontroller.h"
#include "sequencesubtitles.h"
#include "sequencegroups.h"
#include <cmath>

namespace sceneforge::project {
QVariantMap ProjectController::editSequenceSubtitleInfo(const QVariantMap& baseline) const
{
    ProjectInfo info; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline, &info, &draft, &error)) return {{"ready", false}, {"error", error}};
    const auto version = baseline.value("sequence").toMap().value("versionId").toString();
    for (const auto& sequence : draft.editSequences) if (sequence.versionId == version)
        return {{"ready", true}, {"choices", sequenceSubtitleChoices(draft, sequence)},
            {"selection", sequenceSubtitleSelection(draft, sequence, 0, 86400LL * 48000)}};
    return {{"ready", false}, {"error", QStringLiteral("请先选择剪辑版本。")}};
}
bool ProjectController::bindEditSequenceSubtitles(const QVariantMap& baseline, const QString& bindingId, const QString& trackId,
    double sourceIn, double sourceOut, double startSample)
{
    if (!ensureNoPackageTask()) return false;
    for (const auto value : {sourceIn, sourceOut, startSample}) if (!std::isfinite(value) || std::floor(value) != value || value < 0 || value > 86400LL * 48000) {
        setError(QStringLiteral("请输入有效的非负整数字幕毫秒和序列采样位置。")); return false;
    }
    ProjectInfo info; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline, &info, &draft, &error)) { setError(error); return false; }
    const auto version = baseline.value("sequence").toMap().value("versionId").toString();
    for (auto sequence : draft.editSequences) if (sequence.versionId == version) {
        if (!setSequenceSubtitleBinding(draft, &sequence, bindingId, trackId, qint64(sourceIn), qint64(sourceOut), qint64(startSample), &error)) {
            setError(error); return false;
        }
        return commitEditSequence(baseline, sequence, QStringLiteral("字幕来源修订和实际剪辑时间映射已确认；未改写字幕正文和录音。"));
    }
    setError(QStringLiteral("剪辑版本已不存在。")); return false;
}
bool ProjectController::changeEditSequenceSubtitlePresentation(const QVariantMap& baseline, const QString& bindingId, bool visible, int direction)
{
    if (!ensureNoPackageTask()) return false;
    ProjectInfo info; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline, &info, &draft, &error)) { setError(error); return false; }
    const auto version = baseline.value("sequence").toMap().value("versionId").toString();
    for (auto sequence : draft.editSequences) if (sequence.versionId == version) {
        if (!setSequenceSubtitlePresentation(&sequence, bindingId, visible, direction, &error)) { setError(error); return false; }
        return commitEditSequence(baseline, sequence, QStringLiteral("已保存字幕显示状态与顺序；字幕来源及时间映射保持原确认状态。"));
    }
    setError(QStringLiteral("剪辑版本已不存在。")); return false;
}
bool ProjectController::removeEditSequenceSubtitleBinding(const QVariantMap& baseline, const QString& bindingId, bool confirmed)
{
    if (!confirmed) { setError(QStringLiteral("请确认只移除该字幕关联。")); return false; }
    ProjectInfo info; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline, &info, &draft, &error)) { setError(error); return false; }
    const auto version = baseline.value("sequence").toMap().value("versionId").toString();
    for (auto sequence : draft.editSequences) if (sequence.versionId == version) {
        if (!sequence.subtitleBindings.removeIf([&](const auto& link) { return link.id == bindingId; })) {
            setError(QStringLiteral("字幕关联已不存在。")); return false;
        }
        pruneSequenceGroups(&sequence);
        return commitEditSequence(baseline, sequence, QStringLiteral("已移除字幕关联，独立字幕和录音保持可用。"));
    }
    setError(QStringLiteral("剪辑版本已不存在。")); return false;
}
} // 命名空间 sceneforge::project
