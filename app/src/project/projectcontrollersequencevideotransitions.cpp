#include "projectcontroller.h"
#include "sequencevideotransitionplan.h"
#include "editsequencediff.h"

#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace sceneforge::project {
namespace {
const EditSequenceDraft* selected(const ProjectDraft& draft, const QVariantMap& baseline)
{
    const auto version = baseline["sequence"].toMap()["versionId"].toString();
    for (const auto& sequence : draft.editSequences) if (sequence.versionId == version) return &sequence;
    return nullptr;
}
void require(bool ok, const char* error) { if (!ok) throw std::invalid_argument(error); }
QString text(const QJsonObject& value, const char* key)
{ require(value[key].isString(), "转场文字参数类型无效。"); return value[key].toString(); }
qint64 frames(const QJsonObject& value, const char* key)
{
    const auto v = value[key]; const auto number = v.toDouble();
    require(v.isDouble() && std::isfinite(number) && number >= 0 && number <= 86400LL * 240 && std::floor(number) == number,
        "转场时长须为有效的非负整数帧数。"); return qint64(number);
}
QString confirmationKey(const QVariantMap& baseline, const QVariantMap& values)
{
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(QJsonObject{
        {"baseline", QJsonObject::fromVariantMap(baseline)}, {"request", QJsonObject::fromVariantMap(values)}})
        .toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
}
QVariantMap settings(const SequenceVideoTransition& value, media::FrameRate rate)
{
    return {{"operation", "upsert"}, {"id", value.id}, {"name", value.name}, {"kind", value.kind}, {"enabled", value.enabled},
        {"leftClipId", value.leftClipId}, {"rightClipId", value.rightClipId},
        {"beforeFrames", media::frameAtBoundary(value.before, rate)}, {"afterFrames", media::frameAtBoundary(value.after, rate)}};
}
bool plan(const ProjectDraft& draft, const QVariantMap& baseline, const QVariantMap& values, SequenceVideoTransitionPlan* output, QString* error)
{
    try {
        const auto* sequence = selected(draft, baseline); require(sequence, "剪辑版本已不存在。");
        const auto request = QJsonObject::fromVariantMap(values);
        const auto operation = text(request, "operation"), id = text(request, "id");
        auto candidate = sequence->videoTransitions;
        auto previous = std::find_if(candidate.begin(), candidate.end(), [&](const auto& value) { return value.id == id; });
        if (operation == "remove") {
            require(request.size() == 2 && previous != candidate.end(), "要移除的转场已不存在或请求字段无效。");
            candidate.erase(previous);
        } else {
            require(operation == "upsert" && request.size() == 9 && request["enabled"].isBool(), "转场操作或参数无效。");
            const auto before = frames(request, "beforeFrames"), after = frames(request, "afterFrames");
            const media::FrameTime clock(sequence->frameRate);
            require(before <= clock.maximumFrame() && after <= clock.maximumFrame(), "转场时长超过当前版本的 24 小时范围。");
            SequenceVideoTransition value{id, text(request, "name"), text(request, "kind"), request["enabled"].toBool(),
                text(request, "leftClipId"), text(request, "rightClipId"), {}, {}};
            // 切换过版本帧率后，未修改显示帧数时继续保留原精确时长，不因重新打开而产生量化漂移。
            value.before = previous != candidate.end() && media::frameAtBoundary(previous->before, sequence->frameRate) == before
                ? previous->before : media::frameBoundary(before, sequence->frameRate);
            value.after = previous != candidate.end() && media::frameAtBoundary(previous->after, sequence->frameRate) == after
                ? previous->after : media::frameBoundary(after, sequence->frameRate);
            if (previous == candidate.end()) candidate.append(value); else *previous = value;
        }
        return planSequenceVideoTransitions(*sequence, candidate, output, error);
    } catch (const std::exception& failure) { if (error) *error = QString::fromUtf8(failure.what()); return false; }
}
}

QVariantMap ProjectController::editSequenceVideoTransitions(const QVariantMap& baseline) const
{
    ProjectInfo info; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline, &info, &draft, &error)) return {{"ready", false}, {"error", error}};
    const auto* sequence = selected(draft, baseline);
    if (!sequence) return {{"ready", false}, {"error", QStringLiteral("剪辑版本已不存在。")}};
    QVariantList clips, transitions;
    for (const auto& track : sequence->videoTracks) for (const auto& clip : track.clips)
        clips.append(QVariantMap{{"id", clip.id}, {"trackId", track.id}, {"startFrame", clip.startFrame},
            {"durationFrames", sequenceVideoFrameCount(clip, sequence->frameRate)},
            {"label", QStringLiteral("%1 · 第 %2 帧起 · %3").arg(track.name).arg(clip.startFrame).arg(clip.id.left(8))}});
    for (const auto& value : sequence->videoTransitions) {
        SequenceTransitionWindow window; QString reason;
        const bool available = resolveSequenceTransitionWindow(*sequence, value, &window, &reason);
        transitions.append(QVariantMap{{"id", value.id}, {"label", value.name + (value.enabled ? QString{} : QStringLiteral("（已关闭）"))},
            {"settings", settings(value, sequence->frameRate)}, {"available", available},
            {"status", available ? QStringLiteral("范围：第 %1 至 %2 帧（终点不含），共 %3 帧。").arg(window.firstFrame).arg(window.endFrame).arg(window.endFrame - window.firstFrame) : reason}});
    }
    QList<ResolvedVideoTransition> active; QString playbackError;
    resolveSequenceActiveTransitions(*sequence, &active, &playbackError);
    return {{"ready", true}, {"clips", clips}, {"transitions", transitions}, {"playbackError", playbackError},
        {"rateNumerator", sequence->frameRate.numerator}, {"rateDenominator", sequence->frameRate.denominator}};
}
QVariantMap ProjectController::newEditSequenceVideoTransition(const QVariantMap& baseline) const
{
    ProjectInfo info; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline, &info, &draft, &error)) return {{"ready", false}, {"error", error}};
    const auto* sequence = selected(draft, baseline);
    if (!sequence) return {{"ready", false}, {"error", QStringLiteral("剪辑版本已不存在。")}};
    SequenceVideoTransition value; value.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    value.name = QStringLiteral("淡入"); value.kind = "dissolve";
    for (const auto& track : sequence->videoTracks) if (!track.clips.isEmpty()) {
        value.rightClipId = track.clips[0].id;
        value.after = media::frameBoundary(std::min<qint64>(25, sequenceVideoFrameCount(track.clips[0], sequence->frameRate)), sequence->frameRate);
        break;
    }
    return {{"ready", true}, {"values", settings(value, sequence->frameRate)}};
}
QVariantMap ProjectController::previewEditSequenceVideoTransitions(const QVariantMap& baseline, const QVariantMap& values) const
{
    ProjectInfo info; ProjectDraft draft; QString error; SequenceVideoTransitionPlan result;
    if (!captureEditSequence(baseline, &info, &draft, &error) || !plan(draft, baseline, values, &result, &error))
        return {{"ready", false}, {"error", error}};
    const auto* before = selected(draft, baseline);
    return {{"ready", true}, {"canApply", result.sequence != *before}, {"notices", result.notices},
        {"changes", compareSequenceContents(*before, result.sequence)}, {"confirmation", confirmationKey(baseline, values)}};
}
bool ProjectController::applyEditSequenceVideoTransitions(const QVariantMap& baseline, const QVariantMap& values, const QString& confirmation)
{
    ProjectInfo info; ProjectDraft draft; QString error; SequenceVideoTransitionPlan result;
    if (!captureEditSequence(baseline, &info, &draft, &error) || !plan(draft, baseline, values, &result, &error)) { setError(error); return false; }
    if (confirmation.isEmpty() || confirmation != confirmationKey(baseline, values) || result.sequence == *selected(draft, baseline)) {
        setError(QStringLiteral("转场设置已变化或没有差异，请重新预览并确认。")); return false;
    }
    return commitEditSequence(baseline, result.sequence, QStringLiteral("画面转场已保存，请预览核对；可从剪辑历史撤销。"));
}

} // 命名空间 sceneforge::project
