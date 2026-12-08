#include "graphicanimation.h"
#include <algorithm>
#include <cmath>
#include <exception>
#include <cstdint>
#include <utility>

namespace sceneforge::project {
namespace {
// 连分数比较避免大分母的交叉乘积溢出，也不用非标准的 128 位整数。
int compare(media::FrameBoundary a, media::FrameBoundary b)
{
    if (a.numerator < 0 && b.numerator >= 0) return -1;
    if (b.numerator < 0 && a.numerator >= 0) return 1;
    int sign = 1;
    if (a.numerator < 0) { a.numerator = -a.numerator; b.numerator = -b.numerator; sign = -1; }
    for (;;) {
        const auto left = a.numerator/a.denominator, right = b.numerator/b.denominator;
        if (left != right) return (left < right ? -1 : 1)*sign;
        a.numerator %= a.denominator; b.numerator %= b.denominator;
        if (!a.numerator || !b.numerator) return (a.numerator == b.numerator ? 0 : !a.numerator ? -1 : 1)*sign;
        std::swap(a.numerator,a.denominator); std::swap(b.numerator,b.denominator); sign = -sign;
    }
}
struct Product { std::uint64_t low, high; };
Product product(std::uint64_t a, std::uint64_t b)
{
    const std::uint64_t a0=std::uint32_t(a), a1=a>>32, b0=std::uint32_t(b), b1=b>>32;
    auto t=a0*b0; const auto low=std::uint32_t(t);
    t=a1*b0+(t>>32); const auto middle=std::uint32_t(t), high=std::uint32_t(t>>32);
    t=a0*b1+middle;
    return {(t<<32)+low,a1*b1+high+(t>>32)};
}
long double positiveDifference(media::FrameBoundary a,media::FrameBoundary b)
{
    // 先用标准 64 位分肢求精确交叉积之差，再转浮点；相近时间不会因相减丢失间隔。
    const auto p=product(std::uint64_t(a.numerator),std::uint64_t(b.denominator));
    const auto q=product(std::uint64_t(b.numerator),std::uint64_t(a.denominator));
    const auto low=p.low-q.low, high=p.high-q.high-std::uint64_t(p.low<q.low);
    return std::ldexp(static_cast<long double>(high),64)+static_cast<long double>(low);
}
bool bounded(double value, const GraphicAnimationParameter& spec)
{ return std::isfinite(value) && value >= spec.minimum && value <= spec.maximum; }
double evaluate(const GraphicAnimationCurve& curve, media::FrameBoundary time)
{
    if (curve.keys.isEmpty()) return curve.value;
    const auto right = std::upper_bound(curve.keys.cbegin(),curve.keys.cend(),time,
        [](media::FrameBoundary t,const GraphicAnimationKey& key) { return compare(t,key.time) < 0; });
    if (right == curve.keys.cbegin()) return right->value;
    if (right == curve.keys.cend()) return curve.keys.last().value;
    const auto& left = *(right-1);
    if (left.interpolation == "hold") return left.value;
    long double t = std::clamp(positiveDifference(time,left.time)/positiveDifference(right->time,left.time)
        *right->time.denominator/time.denominator,0.L,1.L);
    if (left.interpolation == "smooth") t = t*t*(3-2*t);
    return std::lerp(left.value,right->value,static_cast<double>(t));
}
}
QMap<QString,GraphicAnimationParameter> graphicAnimationParameterSpecs()
{
    return {{"offsetX",{QStringLiteral("水平位移（画幅比例）"),0,-4,4}},
        {"offsetY",{QStringLiteral("垂直位移（画幅比例）"),0,-4,4}},
        {"scaleX",{QStringLiteral("水平缩放（负值翻转）"),1,-10,10}},
        {"scaleY",{QStringLiteral("垂直缩放（负值翻转）"),1,-10,10}},
        {"rotation",{QStringLiteral("旋转角度（允许多圈）"),0,-3600,3600}},
        {"opacity",{QStringLiteral("整体不透明度"),1,0,1}}};
}
int compareGraphicAnimationTimes(media::FrameBoundary a,media::FrameBoundary b) { return compare(a,b); }
GraphicAnimation defaultGraphicAnimation()
{
    GraphicAnimation result; const auto specs = graphicAnimationParameterSpecs();
    for (auto it=specs.cbegin();it!=specs.cend();++it) result.parameters.insert(it.key(),{it->initial,{}});
    return result;
}
bool validateGraphicAnimation(const GraphicAnimation& animation, QString* error)
{
    if (error) error->clear();
    const auto fail = [&](const QString& text) { if (error) *error = text; return false; };
    const auto specs = graphicAnimationParameterSpecs();
    if (!media::validFrameBoundary(animation.offset) || animation.offset.numerator < 0 || animation.parameters.keys() != specs.keys())
        return fail(QStringLiteral("图形动画的内容起点或参数集合无效。"));
    for (auto it=animation.parameters.cbegin();it!=animation.parameters.cend();++it) {
        const auto spec = specs[it.key()];
        if (!bounded(it->value,spec) || it->keys.size()>512) return fail(QStringLiteral("图形动画参数超出范围或关键帧过多。"));
        media::FrameBoundary previous{-1,1};
        for (const auto& key : it->keys) {
            if (!media::validFrameBoundary(key.time) || key.time.numerator < 0 || compare(key.time,previous)<=0
                || !bounded(key.value,spec) || !QStringList{"linear","hold","smooth"}.contains(key.interpolation))
                return fail(QStringLiteral("图形动画关键帧时间、顺序、参数值或插值方式无效。"));
            previous = key.time;
        }
    }
    return true;
}
bool evaluateGraphicAnimation(const GraphicAnimation& animation, media::FrameBoundary localTime,
    GraphicAnimationPose* output, QString* error)
{
    if (error) error->clear();
    if (!output || !validateGraphicAnimation(animation,error)) return false;
    if (!media::validFrameBoundary(localTime)) { if (error) *error = QStringLiteral("图形动画求值时间无效。"); return false; }
    try {
        const auto time = media::subtractFrameBoundaries(localTime,{-animation.offset.numerator,animation.offset.denominator});
        GraphicAnimationPose result;
        if (animation.enabled) {
            const auto value = [&](const char* key) { return evaluate(animation.parameters[QLatin1String(key)],time); };
            result = {value("offsetX"),value("offsetY"),value("scaleX"),value("scaleY"),value("rotation"),value("opacity")};
        }
        *output = result; return true;
    } catch (const std::exception&) { if (error) *error = QStringLiteral("图形动画时间超出 24 小时或精度范围。"); return false; }
}
bool trimGraphicAnimation(const GraphicAnimation& animation, media::FrameBoundary removedTime,
    GraphicAnimation* output, QString* error)
{
    if (error) error->clear();
    if (!output || !validateGraphicAnimation(animation,error)) return false;
    if (!media::validFrameBoundary(removedTime)) { if (error) *error = QStringLiteral("图形动画裁剪时间无效。"); return false; }
    try {
        auto result = animation;
        result.offset = media::subtractFrameBoundaries(animation.offset,{-removedTime.numerator,removedTime.denominator});
        if (!validateGraphicAnimation(result,error)) return false;
        *output = std::move(result); return true;
    } catch (const std::exception&) { if (error) *error = QStringLiteral("图形动画裁剪超过内容范围或时间精度。"); return false; }
}
}
