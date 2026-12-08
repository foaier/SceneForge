#include "videoproxyplan.h"
#include "sequencevideocolor.h"
#include <algorithm>
#include <limits>
#include <numeric>

namespace sceneforge::media {
bool makeVideoProxyPlan(const DecodedStreamProbe& source, int maximumDimension, VideoProxyPlan* output, QString* error)
{
    if (error) error->clear();
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    if (!output || (maximumDimension != 320 && maximumDimension != 640 && maximumDimension != 1280 && maximumDimension != 1920))
        return fail(QStringLiteral("代理长边请选择 320、640、1280 或 1920 像素。"));
    SequenceDisplayInput input;
    if (!sequenceVideoDisplayInput(source, &input, error)) return false;
    // 固定的 Matroska 解封装将平均帧率约分到分子／分母最多 30000；例如 60000/1001 不能精确保留。
    // 在展示生成方案前说明限制，不等编码结束才失败，也不改写原件的实际帧率。
    if (source.frameRate.numerator > 30000)
        return fail(QStringLiteral("当前代理封装无法精确保留 %1/%2 帧率，暂不支持生成该素材的代理。可使用原件预览，原件帧率和剪辑保持不变。")
            .arg(source.frameRate.numerator).arg(source.frameRate.denominator));
    const int longest = std::max(source.width, source.height);
    const auto scale = [&](int extent) {
        if (longest <= maximumDimension) return extent;
        // YUV420 使用偶数尺寸；短边取最近偶数，最终显示比例由精确像素比例保持。
        return std::max(16, int((qint64(extent) * maximumDimension + longest) / (2 * longest)) * 2);
    };
    VideoProxyPlan plan{maximumDimension, scale(source.width), scale(source.height), 0, 1};
    qint64 numerator = qint64(input.aspectNumerator) * source.width * plan.height;
    qint64 denominator = qint64(input.aspectDenominator) * source.height * plan.width;
    const auto divisor = std::gcd(numerator, denominator); numerator /= divisor; denominator /= divisor;
    if (numerator > std::numeric_limits<int>::max() || denominator > std::numeric_limits<int>::max())
        return fail(QStringLiteral("代理无法精确保留当前像素显示比例，请选择其他尺寸。"));
    plan.aspectNumerator = int(numerator); plan.aspectDenominator = int(denominator);
    *output = plan; return true;
}
bool validateVideoProxyCorrespondence(const DecodedStreamProbe& source, const DecodedStreamProbe& proxy,
    const VideoProxyPlan& plan, QString* error)
{
    if (error) error->clear();
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    VideoProxyPlan expected; SequenceDisplayInput checked;
    if (!makeVideoProxyPlan(source, plan.maximumDimension, &expected, error)
        || !sequenceVideoDisplayInput(proxy, &checked, error)) return false;
    if (expected != plan || proxy.streamIndex != 0 || proxy.frameCount != source.frameCount || proxy.frameRate != source.frameRate
        || proxy.width != plan.width || proxy.height != plan.height || proxy.firstTimestamp != 0
        || proxy.attributes["codec"] != "ffv1" || proxy.attributes["container"] != "matroska,webm")
        return fail(QStringLiteral("代理与原件的帧数、帧率、尺寸或文件关系不符，不能用于替代预览。"));
    const auto original = source.attributes["video"].toObject(), derived = proxy.attributes["video"].toObject();
    for (const auto* key : {"pixelFormat", "bitDepth", "colorSpace", "colorPrimaries", "colorTransfer", "colorRange", "chromaLocation"})
        if (original[key] != derived[key]) return fail(QStringLiteral("代理改变了位深或色彩解释，未采用该副本。"));
    if (checked.aspectNumerator != plan.aspectNumerator || checked.aspectDenominator != plan.aspectDenominator)
        return fail(QStringLiteral("代理显示比例与原件不一致，未采用该副本。"));
    return true;
}
} // 命名空间 sceneforge::media
