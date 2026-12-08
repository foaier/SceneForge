#include "projectcontroller.h"
#include "sequencefineedit.h"
#include "editsequencediff.h"
#include "../media/timecode.h"
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <stdexcept>

namespace sceneforge::project {
namespace {
const EditSequenceDraft* selected(const ProjectDraft& draft, const QVariantMap& baseline)
{
    const auto id = baseline.value("sequence").toMap().value("versionId").toString();
    for (const auto& sequence : draft.editSequences) if (sequence.versionId == id) return &sequence;
    return nullptr;
}
QString confirmationKey(const QVariantMap& baseline, const QVariantMap& values)
{
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(QJsonObject{
        {"baseline", QJsonObject::fromVariantMap(baseline)}, {"request", QJsonObject::fromVariantMap(values)}}).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
}
bool plan(const ProjectDraft& draft, const QVariantMap& baseline, const QVariantMap& values, SequenceFineEditPlan* result, QString* error)
{
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    const auto* sequence = selected(draft, baseline);
    if (!sequence || values.keys() != QStringList{"clipId", "delta", "edge", "mode", "operation", "rippleIds"})
        return fail(QStringLiteral("精剪参数或版本无效，请重新读取。"));
    for (const auto* key : {"clipId", "delta", "edge", "mode", "operation"})
        if (values.value(key).metaType().id() != QMetaType::QString) return fail(QStringLiteral("精剪字段类型无效。"));
    const auto type = values.value("rippleIds").metaType().id();
    if (type != QMetaType::QStringList && type != QMetaType::QVariantList) return fail(QStringLiteral("涟漪选择范围无效。"));
    SequenceFineEditRequest request; request.operation = values.value("operation").toString();
    request.clipId = values.value("clipId").toString(); request.edge = values.value("edge").toString();
    for (const auto& value : values.value("rippleIds").toList()) {
        if (value.metaType().id() != QMetaType::QString) return fail(QStringLiteral("涟漪对象身份无效。")); request.rippleIds.append(value.toString());
    }
    bool audio = false;
    for (const auto& track : sequence->audioTracks) for (const auto& clip : track.clips) if (clip.id == request.clipId) audio = true;
    try {
        const auto text = values.value("delta").toString(), mode = values.value("mode").toString();
        if (!QStringList{"frames", "samples", "ndf", "df"}.contains(mode) || (mode == "samples" && !audio))
            return fail(QStringLiteral("画面位移使用帧数或时间码，声音也可使用 48 kHz 采样。"));
        if (mode == "frames" || mode == "samples") {
            bool ok = false; request.delta = text.toLongLong(&ok);
            if (!ok || QString::number(request.delta) != text) return fail(QStringLiteral("请输入规范整数位移，负数向前，正数向后。"));
        } else {
            const bool negative = text.startsWith('-'); const auto number = negative ? text.mid(1) : text;
            const media::Timecode converter(sequence->frameRate, mode == "df" ? media::TimecodeMode::Drop : media::TimecodeMode::NonDrop);
            request.delta = converter.parse(number.toStdString()) * (negative ? -1 : 1);
        }
        const media::FrameTime clock(sequence->frameRate);
        const auto maximum = mode == "samples" ? 86400LL * 48000 : clock.maximumFrame();
        if (request.delta < -maximum || request.delta > maximum) return fail(QStringLiteral("位移超过 24 小时范围。"));
        if (audio && mode != "samples") request.delta = clock.sampleAt(request.delta < 0 ? -request.delta : request.delta, 48000) * (request.delta < 0 ? -1 : 1);
        return planSequenceFineEdit(*sequence, request, result, error);
    } catch (const std::exception& failure) { return fail(QString::fromUtf8(failure.what())); }
}
}
QVariantMap ProjectController::previewEditSequenceFineEdit(const QVariantMap& baseline, const QVariantMap& values) const
{
    ProjectInfo info; ProjectDraft draft; QString error; SequenceFineEditPlan result;
    if (!captureEditSequence(baseline, &info, &draft, &error) || !plan(draft, baseline, values, &result, &error))
        return {{"ready", false}, {"error", error}};
    const auto* original = selected(draft, baseline);
    return {{"ready", true}, {"canApply", result.sequence != *original}, {"notices", result.notices},
        {"changes", compareSequenceContents(*original, result.sequence)}, {"confirmation", confirmationKey(baseline, values)}};
}
bool ProjectController::applyEditSequenceFineEdit(const QVariantMap& baseline, const QVariantMap& values, const QString& confirmation)
{
    ProjectInfo info; ProjectDraft draft; QString error; SequenceFineEditPlan result;
    if (!captureEditSequence(baseline, &info, &draft, &error) || !plan(draft, baseline, values, &result, &error)) { setError(error); return false; }
    if (confirmation.isEmpty() || confirmation != confirmationKey(baseline, values) || result.sequence == *selected(draft, baseline)) {
        setError(QStringLiteral("精剪参数已变化或没有差异，请重新预览并确认。")); return false;
    }
    return commitEditSequence(baseline, result.sequence, QStringLiteral("精剪操作已保存，可从剪辑历史整体撤销。"));
}
}
