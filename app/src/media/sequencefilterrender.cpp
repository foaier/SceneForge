#include "sequencefilterrender.h"
#include "blurframe.h"
#include "sharpenframe.h"
#include "grainframe.h"
#include "styleframe.h"
#include <algorithm>

namespace sceneforge::media {
bool renderSequenceImageFilter(const QImage& input, const project::SequenceVideoEffect& effect,
    qint64 sourceFrame, QImage* output, QString* error)
{
    const auto value = [&](const char* name) { return project::sequenceEffectValue(effect.parameters.value(QLatin1String(name)), sourceFrame); };
    const auto shortSide = std::min(input.width(), input.height());
    if (effect.kind == "blur") return blurDisplayFrame(input, {value("radius") * shortSide, value("strength")}, output, error);
    if (effect.kind == "sharpen") return sharpenDisplayFrame(input,
        {value("radius") * shortSide, value("amount"), value("threshold"), value("strength")}, output, error);
    if (effect.kind == "style") return styleDisplayFrame(input, {effect.mode, value("levels"), value("strength")}, output, error);
    if (effect.kind == "grain") {
        // 不使用受进程随机种子影响的 qHash；同一效果在工作进程和重复定位中保留相同图样。
        std::uint64_t seed = UINT64_C(14695981039346656037);
        for (const auto byte : effect.id.toUtf8()) { seed ^= static_cast<unsigned char>(byte); seed *= UINT64_C(1099511628211); }
        return grainDisplayFrame(input, {value("amount"), std::max(1., value("size") * shortSide),
            value("strength"), effect.mode == "color", seed, sourceFrame}, output, error);
    }
    if (error) *error = QStringLiteral("画面滤镜类型无效。");
    return false;
}
} // 命名空间 sceneforge::media
