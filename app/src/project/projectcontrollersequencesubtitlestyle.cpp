#include "projectcontroller.h"
#include "sequencesubtitlestylecodec.h"
#include "sequencesubtitleoverlays.h"
#include "editsequencediff.h"
#include "sequencelocks.h"
#include <QCryptographicHash>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QJsonDocument>
#include <algorithm>
#include <stdexcept>

namespace sceneforge::project {
namespace {
void check(bool ok,const QString& message) { if (!ok) throw std::invalid_argument(message.toStdString()); }
const EditSequenceDraft* selected(const ProjectDraft& draft,const QVariantMap& baseline)
{
    for (const auto& sequence : draft.editSequences)
        if (sequence.versionId == baseline["sequence"].toMap()["versionId"].toString()) return &sequence;
    return nullptr;
}
const SequenceSubtitleBinding* binding(const EditSequenceDraft& sequence,const QString& id)
{
    for (const auto& item : sequence.subtitleBindings) if (item.id == id) return &item;
    return nullptr;
}
QString confirmationKey(const QVariantMap& baseline,const QVariantMap& values)
{
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(QJsonObject{
        {"baseline",QJsonObject::fromVariantMap(baseline)},{"values",QJsonObject::fromVariantMap(values)}}).toJson(QJsonDocument::Compact),QCryptographicHash::Sha256).toHex());
}
EditSequenceDraft plan(const EditSequenceDraft& sequence,const QVariantMap& values)
{
    check(values.keys() == QStringList{"bindingId","style"} && values["bindingId"].metaType().id() == QMetaType::QString,
        QStringLiteral("字幕样式请求字段无效。"));
    std::optional<SequenceSubtitleStyle> style;
    if (!values["style"].isNull()) style = readSequenceSubtitleStyle(QJsonValue::fromVariant(values["style"]));
    auto result = sequence;
    for (auto& item : result.subtitleBindings) if (item.id == values["bindingId"].toString()) {
        item.style = style; QString error;
        check(validateEditSequence(result,&error),error); check(validateSequenceLockedEdit(sequence,result,&error),error); return result;
    }
    throw std::invalid_argument("字幕关联已不存在。");
}
}
QVariantMap ProjectController::editSequenceSubtitleStyle(const QVariantMap& baseline,const QString& bindingId) const
{
    ProjectInfo info; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline,&info,&draft,&error)) return {{"ready",false},{"error",error}};
    const auto* sequence = selected(draft,baseline); const auto* item = sequence ? binding(*sequence,bindingId) : nullptr;
    if (!item) return {{"ready",false},{"error",QStringLiteral("请选择已保存的字幕关联。")}};
    QList<media::SequenceSubtitleOverlay> overlays;
    if (!collectSequenceSubtitleOverlays(draft,*sequence,&overlays,&error)) return {{"ready",false},{"error",error}};
    int order = 0;
    for (qsizetype index = 0; index < overlays.size(); ++index)
        if (overlays[index].bindingId == bindingId) order = int(overlays.size()-index-1);
    // 与实际画面使用相同的有效关联集合，隐藏或过期关联不能挤占默认字幕位置。
    const auto resolvedDefault = defaultSequenceSubtitleStyle(order);
    const auto style = item->style.value_or(resolvedDefault);
    QVariantList specs; const auto definitions = graphicAnimationParameterSpecs();
    for (auto it = definitions.begin(); it != definitions.end(); ++it)
        specs.append(QVariantMap{{"key",it.key()},{"label",it->label},{"minimum",it->minimum},{"maximum",it->maximum}});
    auto defaultStyle = style; defaultStyle.animation = defaultGraphicAnimation();
    return {{"ready",true},{"exists",item->style.has_value()},{"style",sequenceSubtitleStyleJson(style).toVariantMap()},
        {"defaultStyle",sequenceSubtitleStyleJson(resolvedDefault).toVariantMap()},
        {"defaultAnimation",sequenceSubtitleStyleJson(defaultStyle)["animation"].toVariant()},{"specs",specs},
        {"locked",sequence->lockedIds.contains(bindingId)},
        {"fonts",qobject_cast<QGuiApplication*>(QCoreApplication::instance()) ? QFontDatabase::families() : QStringList{}},
        {"firstFrame",qint64(media::FrameTime(sequence->frameRate).frameAtSample(item->startSample,48000))}};
}
QVariantMap ProjectController::changeSequenceSubtitleAnimation(const QVariantMap& baseline,const QVariantMap& values,const QVariantMap& edit) const
{
    ProjectInfo info; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline,&info,&draft,&error)) return {{"ready",false},{"error",error}};
    try {
        const auto* sequence = selected(draft,baseline); check(sequence,QStringLiteral("剪辑版本已不存在。"));
        const auto candidate = plan(*sequence,values); const auto* item = binding(candidate,values["bindingId"].toString());
        check(item && item->style && item->style->animation,QStringLiteral("请先建立字幕动画。"));
        auto style = *item->style; auto& animation = *style.animation;
        check(edit.keys() == QStringList{"frame","index","interpolation","operation","parameter","value"},QStringLiteral("字幕动画编辑字段无效。"));
        for (const auto* key : {"frame","index","interpolation","operation","parameter"})
            check(edit[key].metaType().id() == QMetaType::QString,QStringLiteral("字幕动画文字字段类型无效。"));
        const auto parameter = edit["parameter"].toString(), operation = edit["operation"].toString();
        check(animation.parameters.contains(parameter),QStringLiteral("字幕动画参数不存在。"));
        auto& curve = animation.parameters[parameter];
        if (operation == "removeKey" || operation == "updateKey") {
            bool ok = false; const auto index = edit["index"].toString().toLongLong(&ok);
            check(ok && index >= 0 && index < curve.keys.size(),QStringLiteral("请选择原有关键帧。"));
            if (operation == "removeKey") curve.keys.removeAt(index);
            else {
                check(QJsonValue::fromVariant(edit["value"]).isDouble(),QStringLiteral("请输入动画数值。"));
                curve.keys[index].value = edit["value"].toDouble(); curve.keys[index].interpolation = edit["interpolation"].toString();
            }
        } else if (operation == "setBase" || operation == "setKey") {
            check(QJsonValue::fromVariant(edit["value"]).isDouble(),QStringLiteral("请输入动画数值。"));
            if (operation == "setBase") curve.value = edit["value"].toDouble();
            else {
                const auto parsed = convertSequencePosition(edit["frame"].toString(),sequence->frameRate.numerator,sequence->frameRate.denominator,"frames","frames");
                check(parsed["ok"].toBool(),parsed["error"].toString());
                const auto time = media::frameBoundary(parsed["frame"].toLongLong(),sequence->frameRate);
                check(time.numerator >= 0,QStringLiteral("字幕关键帧从每句原字幕的第 0 帧开始。"));
                const GraphicAnimationKey key{time,edit["value"].toDouble(),edit["interpolation"].toString()};
                const auto found = std::find_if(curve.keys.begin(),curve.keys.end(),[&](const auto& k){return k.time == time;});
                if (found == curve.keys.end()) curve.keys.append(key); else *found = key;
                std::sort(curve.keys.begin(),curve.keys.end(),[](const auto& a,const auto& b){return compareGraphicAnimationTimes(a.time,b.time) < 0;});
            }
        } else check(false,QStringLiteral("字幕动画操作无效。"));
        check(validateSequenceSubtitleStyle(style,&error),error);
        return {{"ready",true},{"style",sequenceSubtitleStyleJson(style).toVariantMap()}};
    } catch (const std::exception& failure) { return {{"ready",false},{"error",QString::fromUtf8(failure.what())}}; }
}
QVariantMap ProjectController::previewSequenceSubtitleStyle(const QVariantMap& baseline,const QVariantMap& values) const
{
    ProjectInfo info; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline,&info,&draft,&error)) return {{"ready",false},{"error",error}};
    try {
        const auto* sequence = selected(draft,baseline); check(sequence,QStringLiteral("剪辑版本已不存在。"));
        const auto result = plan(*sequence,values);
        return {{"ready",true},{"canApply",result != *sequence},{"changes",compareSequenceContents(*sequence,result)},
            {"confirmation",confirmationKey(baseline,values)},
            {"notice",QStringLiteral("样式只影响当前剪辑中的字幕关联。动画时间从每句原字幕起点计算，裁剪保留进度；关闭自定义样式恢复默认位置和外观。正文、来源映射和其他版本保留。请播放核对长句裁切、重叠和画幅边界。")}};
    } catch (const std::exception& failure) { return {{"ready",false},{"error",QString::fromUtf8(failure.what())}}; }
}
bool ProjectController::applySequenceSubtitleStyle(const QVariantMap& baseline,const QVariantMap& values,const QString& confirmation)
{
    ProjectInfo info; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline,&info,&draft,&error)) { setError(error); return false; }
    try {
        const auto* sequence = selected(draft,baseline); check(sequence,QStringLiteral("剪辑版本已不存在。"));
        const auto result = plan(*sequence,values);
        check(!confirmation.isEmpty() && confirmation == confirmationKey(baseline,values) && result != *sequence,
            QStringLiteral("字幕样式已变化或没有差异，请重新预览并确认。"));
        return commitEditSequence(baseline,result,QStringLiteral("字幕样式与动画已保存，可播放检查实际文字画面。"));
    } catch (const std::exception& failure) { setError(QString::fromUtf8(failure.what())); return false; }
}
}
