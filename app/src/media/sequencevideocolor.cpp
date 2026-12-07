#include "sequencevideocolor.h"
#include <QJsonArray>

namespace sceneforge::media {
bool sequenceVideoDisplayInput(const DecodedStreamProbe& probe, SequenceDisplayInput* output, QString* error)
{
    if (error) error->clear();
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    DecodedStreamProbe checked;
    if (!output || !readDecodedProbe(decodedProbeJson(probe), &checked, error)) return false;
    if (probe.mediaType != "video" || !probe.progressive || !probe.constantFrameRate || !probe.continuous
        || !probe.timestampsKnown || !probe.endKnown || probe.width % 2 || probe.height % 2)
        return fail(QStringLiteral("画面预览需要连续固定帧率、逐行且宽高为偶数的实际视频。"));
    const auto a = probe.attributes["video"].toObject();
    if (a.size() != 18 || !a["interlaced"].isBool() || a["interlaced"].toBool() || !a["topFieldFirst"].isBool()
        || a["topFieldFirst"].toBool() || (a["fieldOrder"] != QJsonValue(0) && a["fieldOrder"] != QJsonValue(1))
        || !a["displayMatrixPresent"].isBool() || !a["displayMatrix"].isArray())
        return fail(QStringLiteral("画面扫描格式或方向信息不完整，不能确认显示方式。"));
    for (const auto* key : {"cropTop", "cropBottom", "cropLeft", "cropRight"})
        if (a[key] != QJsonValue(0)) return fail(QStringLiteral("当前画面预览尚不支持带解码裁边的来源。"));
    const QJsonArray identity{65536, 0, 0, 0, 65536, 0, 0, 0, 1073741824};
    if (a["displayMatrixPresent"].toBool() ? a["displayMatrix"].toArray() != identity : !a["displayMatrix"].toArray().isEmpty())
        return fail(QStringLiteral("当前画面预览尚不支持旋转或其他方向变换，请先明确转换。"));
    const auto pixel = a["pixelFormat"].toString();
    if ((pixel != "yuv420p" && pixel != "yuv420p10le")
        || a["bitDepth"] != QJsonValue(pixel == "yuv420p" ? 8 : 10))
        return fail(QStringLiteral("当前画面预览支持已核验的 8/10 位 YUV420 来源，其他像素格式尚待接入。"));
    SequenceDisplayInput input; input.width = probe.width; input.height = probe.height;
    const auto matrix = a["colorSpace"].toString(), primaries = a["colorPrimaries"].toString(), transfer = a["colorTransfer"].toString();
    if (matrix == "bt709" && primaries == "bt709" && transfer == "bt709") { input.matrix = 1; input.primaries = 1; input.transfer = 1; }
    else if (matrix == "bt2020nc" && primaries == "bt2020" && (transfer == "smpte2084" || transfer == "arib-std-b67")) {
        input.matrix = 9; input.primaries = 9; input.transfer = transfer == "smpte2084" ? 16 : 18;
    } else return fail(QStringLiteral("来源色彩未知或尚不支持，不能自动补为 Rec.709。"));
    const auto range = a["colorRange"].toString(); input.range = range == "tv" ? 1 : range == "pc" ? 2 : 0;
    const QStringList chroma{"unspecified", "left", "center", "topleft", "top", "bottomleft", "bottom"};
    input.chroma = chroma.indexOf(a["chromaLocation"].toString());
    input.aspectNumerator = a["aspectNumerator"].toInt(); input.aspectDenominator = a["aspectDenominator"].toInt();
    if (!input.range || input.chroma < 1 || input.aspectNumerator <= 0 || input.aspectDenominator <= 0
        || a["aspectNumerator"] != QJsonValue(input.aspectNumerator) || a["aspectDenominator"] != QJsonValue(input.aspectDenominator))
        return fail(QStringLiteral("来源范围、色度采样位置或像素显示比例未知，不能猜测显示参数。"));
    *output = input; return true;
}
} // 命名空间 sceneforge::media
