#include "sequencevideoeffect.h"
#include <QSet>
#include <QUuid>
#include <algorithm>
#include <cmath>
#include <iterator>
#include <stdexcept>

namespace sceneforge::project {
bool isSequenceImageFilter(const QString& kind)
{ return kind == "blur" || kind == "sharpen" || kind == "grain" || kind == "style"; }
QMap<QString, SequenceEffectParameterSpec> sequenceEffectParameterSpecs(const QString& kind)
{
    if (kind == "stabilize") return {
        {"radius", {QStringLiteral("平滑半径（原素材帧）"), 12, 0, 120}},
        {"strength", {QStringLiteral("稳定强度"), 1, 0, 1}},
        {"zoom", {QStringLiteral("边缘放大倍数（会裁切画面）"), 1, 1, 4}},
        {"offsetX", {QStringLiteral("水平修偏（画幅比例）"), 0, -1, 1}},
        {"offsetY", {QStringLiteral("垂直修偏（画幅比例）"), 0, -1, 1}},
        {"rotation", {QStringLiteral("旋转修偏（顺时针度数）"), 0, -180, 180}}};
    if (kind == "trackedMask") return {
        {"feather", {QStringLiteral("羽化（画面短边比例，最多 3%）"), 0, 0, .03}},
        {"opacity", {QStringLiteral("遮罩内不透明度"), 1, 0, 1}},
        {"strength", {QStringLiteral("遮罩强度"), 1, 0, 1}},
        {"offsetX", {QStringLiteral("水平修偏（画幅比例）"), 0, -1, 1}},
        {"offsetY", {QStringLiteral("垂直修偏（画幅比例）"), 0, -1, 1}},
        {"scaleX", {QStringLiteral("水平尺寸修偏"), 1, .1, 10}},
        {"scaleY", {QStringLiteral("垂直尺寸修偏"), 1, .1, 10}}};
    if (kind == "blur") return {
        {"radius", {QStringLiteral("模糊半径（画面短边比例）"), .01, 0, .03}},
        {"strength", {QStringLiteral("模糊强度"), 1, 0, 1}}};
    if (kind == "sharpen") return {
        {"radius", {QStringLiteral("锐化细节半径（画面短边比例）"), .003, 0, .03}},
        {"amount", {QStringLiteral("细节增强倍数"), 1, 0, 4}},
        {"threshold", {QStringLiteral("细节阈值（显示 RGB 差值）"), .02, 0, 1}},
        {"strength", {QStringLiteral("锐化强度"), 1, 0, 1}}};
    if (kind == "grain") return {
        {"amount", {QStringLiteral("颗粒明暗幅度"), .05, 0, .5}},
        {"size", {QStringLiteral("颗粒尺寸（画面短边比例，至少一像素）"), .001, 0, .03}},
        {"strength", {QStringLiteral("颗粒强度"), 1, 0, 1}}};
    if (kind == "style") return {
        {"levels", {QStringLiteral("色阶数量（仅色阶化使用，取整）"), 8, 2, 32}},
        {"strength", {QStringLiteral("风格强度"), 1, 0, 1}}};
    if (kind == "transform") return {
        {"x", {QStringLiteral("水平位移（画幅比例）"), 0, -4, 4}},
        {"y", {QStringLiteral("垂直位移（画幅比例）"), 0, -4, 4}},
        {"scaleX", {QStringLiteral("水平缩放（负值翻转）"), 1, -16, 16}},
        {"scaleY", {QStringLiteral("垂直缩放（负值翻转）"), 1, -16, 16}},
        {"rotation", {QStringLiteral("顺时针旋转（度）"), 0, -3600, 3600}}};
    if (kind == "crop") return {
        {"left", {QStringLiteral("左侧裁去比例"), 0, 0, 1}}, {"right", {QStringLiteral("右侧裁去比例"), 0, 0, 1}},
        {"top", {QStringLiteral("上侧裁去比例"), 0, 0, 1}}, {"bottom", {QStringLiteral("下侧裁去比例"), 0, 0, 1}}};
    if (kind == "composite") return {{"opacity", {QStringLiteral("不透明度"), 1, 0, 1}}};
    if (kind == "mask") return {
        {"feather", {QStringLiteral("羽化（画面短边比例，最多 3%）"), 0, 0, .03}},
        {"opacity", {QStringLiteral("遮罩内不透明度"), 1, 0, 1}},
        {"strength", {QStringLiteral("遮罩强度"), 1, 0, 1}}};
    if (kind == "chromaKey") return {
        {"keyRed", {QStringLiteral("背景取色：红"), 0, 0, 1}},
        {"keyGreen", {QStringLiteral("背景取色：绿"), 1, 0, 1}},
        {"keyBlue", {QStringLiteral("背景取色：蓝"), 0, 0, 1}},
        {"similarity", {QStringLiteral("背景颜色容差"), .12, 0, 1}},
        {"softness", {QStringLiteral("颜色边缘过渡"), .1, 0, 1}},
        {"edge", {QStringLiteral("前景边缘（负收缩／正扩展，短边比例）"), 0, -.03, .03}},
        {"feather", {QStringLiteral("羽化（画面短边比例，最多 3%）"), 0, 0, .03}},
        {"spill", {QStringLiteral("背景主色溢出削减"), 0, 0, 1}},
        {"strength", {QStringLiteral("色键强度"), 1, 0, 1}}};
    if (kind == "colorGrade") return {
        {"exposure", {QStringLiteral("曝光（档）"), 0, -8, 8}},
        {"temperature", {QStringLiteral("冷暖偏移（负冷／正暖）"), 0, -1, 1}},
        {"tint", {QStringLiteral("色调偏移（负绿／正洋红）"), 0, -1, 1}},
        {"contrast", {QStringLiteral("对比度"), 1, 0, 4}},
        {"saturation", {QStringLiteral("饱和度"), 1, 0, 3}},
        {"red", {QStringLiteral("红色平衡"), 1, 0, 4}},
        {"green", {QStringLiteral("绿色平衡"), 1, 0, 4}},
        {"blue", {QStringLiteral("蓝色平衡"), 1, 0, 4}},
        {"curve25", {QStringLiteral("RGB 曲线：25% 输入对应的输出"), .25, 0, 1}},
        {"curve50", {QStringLiteral("RGB 曲线：50% 输入对应的输出"), .5, 0, 1}},
        {"curve75", {QStringLiteral("RGB 曲线：75% 输入对应的输出"), .75, 0, 1}},
        {"strength", {QStringLiteral("调色强度"), 1, 0, 1}}};
    return {};
}
SequenceVideoEffect defaultSequenceVideoEffect(const QString& kind, qint64 sourceFrames, const QString& id)
{
    SequenceVideoEffect effect;
    effect.id = id; effect.kind = kind; effect.endFrame = sourceFrames;
    effect.name = kind == "transform" ? QStringLiteral("画面变换") : kind == "crop" ? QStringLiteral("画面裁切")
        : kind == "colorGrade" ? QStringLiteral("基础调色") : kind == "mask" ? QStringLiteral("遮罩与蒙版")
        : kind == "chromaKey" ? QStringLiteral("色键与背景替换") : kind == "blur" ? QStringLiteral("柔化模糊")
        : kind == "sharpen" ? QStringLiteral("细节锐化") : kind == "grain" ? QStringLiteral("画面颗粒")
        : kind == "style" ? QStringLiteral("画面风格") : kind == "stabilize" ? QStringLiteral("画面稳定")
        : kind == "trackedMask" ? QStringLiteral("运动跟踪遮罩") : QStringLiteral("透明度与混合");
    effect.mode = kind == "transform" ? QStringLiteral("contain") : kind == "composite" ? QStringLiteral("normal")
        : kind == "grain" ? QStringLiteral("mono") : kind == "style" ? QStringLiteral("monochrome")
        : kind == "stabilize" ? QStringLiteral("smooth") : QString{};
    if (kind == "trackedMask" || kind == "stabilize") effect.enabled = false;
    const auto specs = sequenceEffectParameterSpecs(kind);
    for (auto it = specs.begin(); it != specs.end(); ++it) effect.parameters.insert(it.key(), {it->initial, {}});
    if (kind == "mask" || kind == "trackedMask") {
        effect.mask = SequenceVideoMask{};
        effect.mask->contours = {{QUuid::createUuid().toString(QUuid::WithoutBraces), {{0, 0}, {1, 0}, {1, 1}, {0, 1}}}};
    }
    return effect;
}
bool validateSequenceVideoEffects(const QList<SequenceVideoEffect>& effects, qint64 sourceFrames, QString* error)
{
    if (error) error->clear();
    const auto fail = [&](const QString& text) { if (error) *error = text; return false; };
    if (sourceFrames < 1 || sourceFrames > 86400LL * 240 || effects.size() > 32)
        return fail(QStringLiteral("画面效果最多 32 项，来源范围须有效。"));
    QSet<QString> ids; qsizetype keyCount = 0;
    for (const auto& effect : effects) {
        const auto uuid = QUuid::fromString(effect.id); const auto specs = sequenceEffectParameterSpecs(effect.kind);
        if (uuid.isNull() || uuid.toString(QUuid::WithoutBraces) != effect.id || ids.contains(effect.id)
            || effect.name.trimmed().isEmpty() || effect.name.size() > 200 || effect.name.contains(QChar::Null)
            || specs.isEmpty() || effect.parameters.keys() != specs.keys()
            || effect.firstFrame < 0 || effect.endFrame <= effect.firstFrame || effect.endFrame > sourceFrames)
            return fail(QStringLiteral("画面效果身份、名称、类型、参数或原素材作用范围无效。"));
        ids.insert(effect.id);
        if ((effect.kind == "transform" && !QStringList{"contain", "cover", "stretch"}.contains(effect.mode))
            || (effect.kind == "composite" && !QStringList{"normal", "multiply", "screen"}.contains(effect.mode))
            || (effect.kind == "grain" && !QStringList{"mono", "color"}.contains(effect.mode))
            || (effect.kind == "style" && !QStringList{"monochrome", "sepia", "posterize"}.contains(effect.mode))
            || (effect.kind == "stabilize" && !QStringList{"smooth", "lock"}.contains(effect.mode))
            || ((effect.kind != "transform" && effect.kind != "composite" && effect.kind != "grain" && effect.kind != "style" && effect.kind != "stabilize") && !effect.mode.isEmpty()))
            return fail(QStringLiteral("画面适配或混合方式无效。"));
        if ((effect.kind == "mask" || effect.kind == "trackedMask") != effect.mask.has_value()) return fail(QStringLiteral("仅遮罩效果须包含轮廓和形状关键帧。"));
        if (effect.motion) {
            if ((effect.kind != "stabilize" && effect.kind != "trackedMask")
                || (effect.kind == "stabilize") != (effect.motion->settings.kind == media::FrameMotionKind::camera))
                return fail(QStringLiteral("运动分析的类型与效果不符。"));
            if (!validateSequenceMotionTrack(*effect.motion,sourceFrames,error)) return false;
        }
        if (effect.mask) {
            if (!validateSequenceVideoMask(*effect.mask, effect.firstFrame, effect.endFrame, error)) return false;
            keyCount += effect.mask->keys.size();
        }
        for (auto it = effect.parameters.begin(); it != effect.parameters.end(); ++it) {
            const auto spec = specs.value(it.key());
            const auto validValue = [&](double number) { return std::isfinite(number) && number >= spec.minimum && number <= spec.maximum; };
            keyCount += it->keys.size();
            if (!validValue(it->value) || it->keys.size() > 512 || keyCount > 8192)
                return fail(QStringLiteral("效果参数超出范围，或关键帧超过每参数 512／每片段 8192 项。"));
            qint64 previous = -1;
            for (const auto& key : it->keys) {
                if (key.frame <= previous || key.frame < effect.firstFrame || key.frame >= effect.endFrame || !validValue(key.value)
                    || !QStringList{"linear", "hold", "smooth"}.contains(key.interpolation))
                    return fail(QStringLiteral("关键帧须在效果范围内严格递增且不重复，数值和插值方式须有效。"));
                previous = key.frame;
            }
        }
    }
    return true;
}
double sequenceEffectValue(const SequenceEffectCurve& curve, qint64 frame)
{
    if (curve.keys.isEmpty()) return curve.value;
    const auto next = std::upper_bound(curve.keys.begin(), curve.keys.end(), frame,
        [](qint64 position, const SequenceEffectKey& key) { return position < key.frame; });
    if (next == curve.keys.begin()) return next->value;
    const auto& first = *std::prev(next);
    if (next == curve.keys.end() || first.interpolation == "hold") return first.value;
    double progress = double(frame - first.frame) / double(next->frame - first.frame);
    if (first.interpolation == "smooth") progress = progress * progress * (3 - 2 * progress);
    return std::lerp(first.value, next->value, progress);
}
} // 命名空间 sceneforge::project
