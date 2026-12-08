#include "projectcontroller.h"
#include "sequencevideoretimeplan.h"
#include "editsequencediff.h"
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace sceneforge::project {
namespace {
const EditSequenceDraft* selected(const ProjectDraft& draft, const QVariantMap& baseline)
{
    const auto versionId = baseline["sequence"].toMap()["versionId"].toString();
    for (const auto& value : draft.editSequences) if (value.versionId == versionId) return &value;
    return nullptr;
}
QString confirmationKey(const QVariantMap& baseline, const QVariantMap& values)
{
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(QJsonObject{
        {"baseline", QJsonObject::fromVariantMap(baseline)}, {"request", QJsonObject::fromVariantMap(values)}})
        .toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
}
qint64 integer(const QJsonObject& values, const char* key, qint64 minimum, qint64 maximum)
{
    const auto value = values[QLatin1String(key)]; const auto number = value.toDouble();
    if (!value.isDouble() || !std::isfinite(number) || number < minimum || number > maximum || std::floor(number) != number)
        throw std::invalid_argument("变速或定格的整数参数无效。");
    return qint64(number);
}
bool plan(const ProjectDraft& draft, const QVariantMap& baseline, const QVariantMap& values, SequenceVideoRetimePlan* output, QString* error)
{
    try {
        const auto* sequence = selected(draft, baseline); const auto v = QJsonObject::fromVariantMap(values);
        if (!sequence || v.size() != 8 || !v["clipId"].isString() || !v["reverse"].isBool())
            throw std::invalid_argument("画面时间重映射的版本或参数无效。");
        const SequenceVideoRetimeRequest request{v["clipId"].toString(), integer(v, "sourceIn", 0, 86400LL * 240),
            integer(v, "sourceOut", 1, 86400LL * 240), {int(integer(v, "numerator", 1, 1000)), int(integer(v, "denominator", 1, 1000))},
            v["reverse"].toBool(), integer(v, "freezeFrame", -1, 86400LL * 240 - 1), integer(v, "freezeDuration", 0, 86400LL * 240)};
        return planSequenceVideoRetime(*sequence, request, output, error);
    } catch (const std::exception& failure) { if (error) *error = QString::fromUtf8(failure.what()); return false; }
}
}
QVariantMap ProjectController::editSequenceVideoRetime(const QVariantMap& baseline) const
{
    ProjectInfo info; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline, &info, &draft, &error)) return {{"ready", false}, {"error", error}};
    const auto* sequence = selected(draft, baseline);
    if (!sequence) return {{"ready", false}, {"error", QStringLiteral("剪辑版本已不存在。")}};
    QVariantList clips;
    for (const auto& track : sequence->videoTracks) for (const auto& clip : track.clips) {
        const auto length = sequenceVideoFrameCount(clip, sequence->frameRate);
        const auto first = sequenceVideoSourcePosition(clip, sequence->frameRate, 0);
        const auto last = sequenceVideoSourcePosition(clip, sequence->frameRate, length - 1);
        const auto retime = clip.retime.value_or(SequenceVideoRetime{});
        const bool whole = !clip.window || (clip.window->first == clip.window->origin.start
            && clip.window->last == media::shiftFrameBoundary(clip.window->origin.start, clip.window->origin.durationFrames, clip.window->origin.durationRate));
        clips.append(QVariantMap{{"id", clip.id}, {"label", QStringLiteral("%1 · 第 %2 帧起 · %3").arg(track.name).arg(clip.startFrame).arg(clip.id.left(8))},
            {"sourceFrames", clip.sourceFrameCount}, {"sourceRateNumerator", clip.sourceRate.numerator}, {"sourceRateDenominator", clip.sourceRate.denominator},
            {"durationFrames", length}, {"startFrame", clip.startFrame},
            // 默认编辑当前实际读取范围；裁剪或原件余量不被无提示扩展回原始完整选区。
            {"sourceIn", whole ? clip.sourceIn : std::min(first, last)}, {"sourceOut", whole ? clip.sourceOut : std::max(first, last) + 1},
            {"numerator", retime.speed.numerator}, {"denominator", retime.speed.denominator},
            {"reverse", retime.reverse}, {"freezeFrame", retime.freezeFrame},
            {"locked", sequence->lockedIds.contains(track.id) || sequence->lockedIds.contains(clip.id)}});
    }
    return {{"ready", true}, {"clips", clips}, {"rateNumerator", sequence->frameRate.numerator}, {"rateDenominator", sequence->frameRate.denominator}};
}
QVariantMap ProjectController::previewEditSequenceVideoRetime(const QVariantMap& baseline, const QVariantMap& values) const
{
    ProjectInfo info; ProjectDraft draft; QString error; SequenceVideoRetimePlan result;
    if (!captureEditSequence(baseline, &info, &draft, &error) || !plan(draft, baseline, values, &result, &error))
        return {{"ready", false}, {"error", error}};
    const auto* before = selected(draft, baseline);
    return {{"ready", true}, {"canApply", result.sequence != *before}, {"notices", result.notices},
        {"changes", compareSequenceContents(*before, result.sequence)}, {"confirmation", confirmationKey(baseline, values)}};
}
bool ProjectController::applyEditSequenceVideoRetime(const QVariantMap& baseline, const QVariantMap& values, const QString& confirmation)
{
    ProjectInfo info; ProjectDraft draft; QString error; SequenceVideoRetimePlan result;
    if (!captureEditSequence(baseline, &info, &draft, &error) || !plan(draft, baseline, values, &result, &error)) { setError(error); return false; }
    if (confirmation.isEmpty() || confirmation != confirmationKey(baseline, values) || result.sequence == *selected(draft, baseline)) {
        setError(QStringLiteral("变速参数已变化或没有差异，请重新预览影响并确认。")); return false;
    }
    return commitEditSequence(baseline, result.sequence, QStringLiteral("画面时间重映射已保存，请预览并核对声音与字幕，可从历史撤销。"));
}
} // 命名空间 sceneforge::project
