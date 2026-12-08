#include "projectcontroller.h"
#include "graphicanimationcodec.h"
#include "editsequencediff.h"
#include "sequencelocks.h"
#include <QCryptographicHash>
#include <QJsonDocument>
#include <algorithm>
#include <stdexcept>

namespace sceneforge::project {
namespace {
const EditSequenceDraft* selected(const ProjectDraft& draft,const QVariantMap& baseline)
{
    const auto id = baseline["sequence"].toMap()["versionId"].toString();
    for (const auto& sequence : draft.editSequences) if (sequence.versionId == id) return &sequence;
    return nullptr;
}
void check(bool ok,const QString& message) { if (!ok) throw std::invalid_argument(message.toStdString()); }
QString confirmationKey(const QVariantMap& baseline,const QVariantMap& values)
{
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(QJsonObject{
        {"baseline",QJsonObject::fromVariantMap(baseline)},{"values",QJsonObject::fromVariantMap(values)}}).toJson(QJsonDocument::Compact),QCryptographicHash::Sha256).toHex());
}
const SequenceGraphicClip* clip(const EditSequenceDraft& sequence,const QString& id)
{
    for (const auto& track : sequence.graphicTracks) for (const auto& value : track.clips) if (value.id == id) return &value;
    return nullptr;
}
EditSequenceDraft plan(const EditSequenceDraft& sequence,const QVariantMap& values)
{
    check(values.keys() == QStringList{"animation","clipId"} && values["clipId"].metaType().id() == QMetaType::QString,QStringLiteral("图形动画请求字段无效。"));
    std::optional<GraphicAnimation> animation;
    if (!values["animation"].isNull()) animation = readGraphicAnimation(QJsonValue::fromVariant(values["animation"]));
    auto result = sequence;
    for (auto& track : result.graphicTracks) for (auto& item : track.clips) if (item.id == values["clipId"].toString()) {
        // 裁剪偏移属于剪辑时间，编辑曲线不能偷偷重置已经裁去的内容。
        if (animation) check(animation->offset == (item.animation ? item.animation->offset : media::FrameBoundary{}),QStringLiteral("动画内容起点已变化，请重新读取。"));
        item.animation = animation; QString error;
        check(validateEditSequence(result,&error),error); check(validateSequenceLockedEdit(sequence,result,&error),error); return result;
    }
    throw std::invalid_argument("图形片段已不存在。");
}
}
QVariantMap ProjectController::editGraphicAnimation(const QVariantMap& baseline,const QString& clipId) const
{
    ProjectInfo info; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline,&info,&draft,&error)) return {{"ready",false},{"error",error}};
    const auto* sequence = selected(draft,baseline); const auto* item = sequence ? clip(*sequence,clipId) : nullptr;
    if (!item) return {{"ready",false},{"error",QStringLiteral("请选择已保存的图形片段。")}};
    QVariantList specs; const auto definitions = graphicAnimationParameterSpecs();
    for (auto it = definitions.begin(); it != definitions.end(); ++it)
        specs.append(QVariantMap{{"key",it.key()},{"label",it->label},{"minimum",it->minimum},{"maximum",it->maximum}});
    bool locked = sequence->lockedIds.contains(clipId);
    for (const auto& track : sequence->graphicTracks) if (sequence->lockedIds.contains(track.id))
        for (const auto& c : track.clips) locked = locked || c.id == clipId;
    return {{"ready",true},{"name",item->name},{"locked",locked},{"specs",specs},
        {"animation",graphicAnimationJson(item->animation.value_or(defaultGraphicAnimation())).toVariantMap()},
        {"exists",item->animation.has_value()},{"firstFrame",qint64(media::frameAtBoundary(item->start,sequence->frameRate))},
        {"endFrame",qint64(media::frameAtBoundary(item->end,sequence->frameRate))}};
}
QVariantMap ProjectController::changeGraphicAnimation(const QVariantMap& baseline,const QVariantMap& values,const QVariantMap& edit) const
{
    ProjectInfo info; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline,&info,&draft,&error)) return {{"ready",false},{"error",error}};
    try {
        const auto* sequence = selected(draft,baseline); check(sequence,QStringLiteral("剪辑版本已不存在。"));
        const auto candidate = plan(*sequence,values); const auto* item = clip(candidate,values["clipId"].toString());
        check(item && item->animation.has_value(),QStringLiteral("请先建立动画。"));
        auto animation = *item->animation;
        check(edit.keys() == QStringList{"frame","index","interpolation","operation","parameter","value"},QStringLiteral("动画编辑字段不完整。"));
        for (const auto* key : {"frame","index","interpolation","operation","parameter"})
            check(edit[key].metaType().id() == QMetaType::QString,QStringLiteral("动画编辑文字字段类型无效。"));
        const auto op = edit["operation"].toString(), parameter = edit["parameter"].toString();
        check(animation.parameters.contains(parameter),QStringLiteral("动画参数不存在。"));
        auto& curve = animation.parameters[parameter];
        if (op == "removeKey") {
            bool ok = false; const auto index = edit["index"].toString().toLongLong(&ok);
            check(ok && index >= 0 && index < curve.keys.size(),QStringLiteral("请选择要移除的关键帧。")); curve.keys.removeAt(index);
        } else if (op == "setBase" || op == "setKey" || op == "updateKey") {
            const auto type = edit["value"].metaType().id();
            check(type == QMetaType::Double || type == QMetaType::Int || type == QMetaType::LongLong,QStringLiteral("请输入有效动画数值。"));
            const double value = edit["value"].toDouble();
            if (op == "setBase") curve.value = value;
            else if (op == "updateKey") {
                bool ok = false; const auto index = edit["index"].toString().toLongLong(&ok);
                check(ok && index >= 0 && index < curve.keys.size(),QStringLiteral("请选择要修正的关键帧。"));
                curve.keys[index].value = value; curve.keys[index].interpolation = edit["interpolation"].toString();
            }
            else {
                const auto parsed = convertSequencePosition(edit["frame"].toString(),sequence->frameRate.numerator,sequence->frameRate.denominator,"frames","frames");
                check(parsed["ok"].toBool(),parsed["error"].toString()); const auto frame = parsed["frame"].toLongLong();
                check(frame >= media::frameAtBoundary(item->start,sequence->frameRate) && frame < media::frameAtBoundary(item->end,sequence->frameRate),QStringLiteral("关键帧须在当前图形的显示范围内。"));
                const auto local = media::subtractFrameBoundaries(media::frameBoundary(frame,sequence->frameRate),item->start);
                auto time = media::subtractFrameBoundaries(local,{-animation.offset.numerator,animation.offset.denominator});
                // 入点可能因换帧率对齐到原精确入点之前；此时只允许贴到内容零点。
                if (time.numerator < 0) time = {};
                GraphicAnimationKey key{time,value,edit["interpolation"].toString()};
                const auto existing = std::find_if(curve.keys.begin(),curve.keys.end(),[&](const auto& k) { return k.time == time; });
                if (existing != curve.keys.end()) *existing = key;
                else {
                    curve.keys.append(key);
                    std::sort(curve.keys.begin(),curve.keys.end(),[](const auto& a,const auto& b) {
                        return compareGraphicAnimationTimes(a.time,b.time) < 0;
                    });
                }
            }
        } else check(false,QStringLiteral("动画操作类型无效。"));
        check(validateGraphicAnimation(animation,&error),error);
        return {{"ready",true},{"animation",graphicAnimationJson(animation).toVariantMap()}};
    } catch (const std::exception& failure) { return {{"ready",false},{"error",QString::fromUtf8(failure.what())}}; }
}
QVariantMap ProjectController::previewGraphicAnimation(const QVariantMap& baseline,const QVariantMap& values) const
{
    ProjectInfo info; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline,&info,&draft,&error)) return {{"ready",false},{"error",error}};
    try {
        const auto* sequence = selected(draft,baseline); check(sequence,QStringLiteral("剪辑版本已不存在。"));
        const auto result = plan(*sequence,values);
        return {{"ready",true},{"canApply",result != *sequence},{"changes",compareSequenceContents(*sequence,result)},
            {"confirmation",confirmationKey(baseline,values)},
            {"notice",QStringLiteral("只修改当前图形动画。参数按内容时间求值，裁剪保留相位，移动不重启；关闭动画恢复基础样式。动画区间外保持最近关键帧值，原图和其他版本保留。")}};
    } catch (const std::exception& failure) { return {{"ready",false},{"error",QString::fromUtf8(failure.what())}}; }
}
bool ProjectController::applyGraphicAnimation(const QVariantMap& baseline,const QVariantMap& values,const QString& confirmation)
{
    ProjectInfo info; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline,&info,&draft,&error)) { setError(error); return false; }
    try {
        const auto* sequence = selected(draft,baseline); check(sequence,QStringLiteral("剪辑版本已不存在。"));
        const auto result = plan(*sequence,values);
        check(!confirmation.isEmpty() && confirmation == confirmationKey(baseline,values) && result != *sequence,QStringLiteral("动画参数已变化或没有差异，请重新预览影响并确认。"));
        return commitEditSequence(baseline,result,QStringLiteral("图形动画已保存，可播放检查关键帧间的实际画面。"));
    } catch (const std::exception& failure) { setError(QString::fromUtf8(failure.what())); return false; }
}
}
