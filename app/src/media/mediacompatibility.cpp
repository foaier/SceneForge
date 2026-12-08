#include "mediacompatibility.h"
#include "sequencevideocolor.h"
#include <QJsonArray>

namespace sceneforge::media {
namespace {
bool unknown(const QString& value)
{ return value.isEmpty() || value == "unknown" || value == "unspecified" || value == "reserved"; }
}
MediaSupportAssessment assessMediaCompatibility(const DecodedStreamProbe& probe, const project::SequenceFormat& target)
{
    MediaSupportAssessment result; DecodedStreamProbe checked; QString error;
    if (!readDecodedProbe(decodedProbeJson(probe), &checked, &error)) {
        result.reasons.append(QStringLiteral("尚无有效的完整解码结果，属性和处理能力待核验。")); return result;
    }
    result.status = MediaSupportStatus::Supported;
    const auto issue = [&](MediaSupportStatus status, const QString& reason) {
        if (int(status) > int(result.status)) result.status = status;
        result.reasons.append(reason);
    };
    if (!probe.timestampsKnown || !probe.endKnown)
        issue(MediaSupportStatus::Pending, QStringLiteral("起止时间或时间戳未知，暂不能进入精确剪辑及预览。"));
    else if (!probe.continuous)
        issue(MediaSupportStatus::Unsupported, QStringLiteral("时间戳存在不连续，当前剪辑不支持自动补帧或补静音；请先生成连续时间的新副本。"));
    if (probe.mediaType == "audio") {
        if (probe.sampleRate > 96000 || probe.channels > 2)
            issue(MediaSupportStatus::Unsupported, QStringLiteral("当前剪辑仅处理 8–96 kHz 单／双声道，请先另存该范围的声音副本。"));
        if (probe.sampleRate != 48000)
            result.adaptations.append(QStringLiteral("实际 %1 Hz → 混音 48000 Hz；按原时长重采样，需试听高频与边缘。 ").arg(probe.sampleRate));
        if (probe.channels == 2 && target.channels == 1)
            issue(MediaSupportStatus::Limited, QStringLiteral("双声道将左右各取一半合成单声道，反相信号可能抵消；确认后添加，并试听对白。"));
        if (probe.channels == 1 && target.channels == 2)
            result.adaptations.append(QStringLiteral("单声道将在左右同声播放，不产生新的空间信息。"));
        result.adaptations.append(QStringLiteral("范围按实际解码采样计算，压缩音频可能保留编码填充；请核对开头与结尾。"));
    } else {
        const auto video = probe.attributes["video"].toObject();
        if (!probe.constantFrameRate)
            issue(probe.frameRate.numerator > 0 ? MediaSupportStatus::Unsupported : MediaSupportStatus::Pending,
                QStringLiteral("未核实为固定帧率；当前不能将可变或未知帧率素材直接纳入逐帧剪辑，请先另存并核验固定帧率副本。"));
        if (!probe.progressive || video["interlaced"].toBool())
            issue(MediaSupportStatus::Unsupported, QStringLiteral("当前不支持隔行素材，请先另存逐行副本。"));
        if (probe.width % 2 || probe.height % 2)
            issue(MediaSupportStatus::Unsupported, QStringLiteral("当前视频预览要求偶数宽高，请先另存尺寸适配副本。"));
        const auto pixel = video["pixelFormat"].toString(); const auto depth = video["bitDepth"].toInt();
        if (unknown(pixel) || depth <= 0)
            issue(MediaSupportStatus::Pending, QStringLiteral("像素格式或位深未知，不能确认画面处理方式。"));
        else if ((pixel != "yuv420p" && pixel != "yuv420p10le") || (depth != 8 && depth != 10))
            issue(MediaSupportStatus::Unsupported, QStringLiteral("当前画面处理仅支持已核验的 8／10 位 YUV420；请保留原件并另存兼容副本。"));
        const auto matrix = video["colorSpace"].toString(), primaries = video["colorPrimaries"].toString();
        const auto transfer = video["colorTransfer"].toString(), range = video["colorRange"].toString();
        const bool sdr = matrix == "bt709" && primaries == "bt709" && transfer == "bt709";
        const bool hdr = matrix == "bt2020nc" && primaries == "bt2020" && (transfer == "smpte2084" || transfer == "arib-std-b67");
        if (unknown(matrix) || unknown(primaries) || unknown(transfer) || unknown(range))
            issue(MediaSupportStatus::Pending, QStringLiteral("色彩矩阵、原色、传递函数或范围存在未知字段，不自动按 Rec.709 解释。请确认来源色彩后另存带正确标记的副本。"));
        else if (!sdr && !hdr)
            issue(MediaSupportStatus::Unsupported, QStringLiteral("当前未支持此色彩组合；可另存明确标记的 SDR Rec.709 或 BT.2020 HLG／PQ 副本。"));
        else if (hdr)
            issue(MediaSupportStatus::Limited, QStringLiteral("HLG／PQ 以固定 1000 nit 峰值假定进行 SDR 显示映射，高光与饱和度可能改变；不能据此确认 HDR 交付。请确认后对照原片检查。"));
        if (unknown(video["chromaLocation"].toString()) || video["aspectNumerator"].toInt() <= 0 || video["aspectDenominator"].toInt() <= 0)
            issue(MediaSupportStatus::Pending, QStringLiteral("色度采样位置或像素显示比例未知，不能猜测预览参数。"));
        const QJsonArray identity{65536, 0, 0, 0, 65536, 0, 0, 0, 1073741824};
        if (video["displayMatrixPresent"].toBool() && video["displayMatrix"].toArray() != identity)
            issue(MediaSupportStatus::Unsupported, QStringLiteral("素材带方向变换，当前未应用该变换；请先另存正确方向的副本。"));
        for (const auto* key : {"cropTop", "cropBottom", "cropLeft", "cropRight"}) if (video[key].toInteger() != 0) {
            issue(MediaSupportStatus::Unsupported, QStringLiteral("素材包含解码裁边，当前未支持；请先另存完成裁边的副本。")); break;
        }
        // 与实际画面入口保持一致；不能仅因为上面列出的常见条件通过就放行。
        SequenceDisplayInput display;
        if (!sequenceVideoDisplayInput(probe, &display, &error) && result.canProcess())
            issue(MediaSupportStatus::Unsupported, error + QStringLiteral(" 可另存并重新核验兼容副本。"));
        if (probe.width > 3840 || probe.height > 3840 || qint64(probe.width) * probe.height > 3840LL * 2160
            || qint64(probe.frameRate.numerator) > 60LL * probe.frameRate.denominator)
            issue(MediaSupportStatus::Limited, QStringLiteral("高于 UHD 或 60 fps，当前仅在资源限额内有界处理；不保证实时播放，需缩短预览区间并检查实际结果。"));
        if (probe.frameRate != target.frameRate)
            result.adaptations.append(QStringLiteral("%1/%2 → %3/%4 帧/秒，按实际时间重复或抽取帧，无运动插值。")
                .arg(probe.frameRate.numerator).arg(probe.frameRate.denominator).arg(target.frameRate.numerator).arg(target.frameRate.denominator));
        result.adaptations.append(QStringLiteral("素材 %1×%2 → 版本 %3×%4，按显示比例留边适配；放大不增加细节。")
            .arg(probe.width).arg(probe.height).arg(target.width).arg(target.height));
        result.adaptations.append(QStringLiteral("当前预览为 sRGB 显示画面，不能作为成片色彩输出已验证的证明。"));
    }
    return result;
}
QString mediaSupportKey(MediaSupportStatus status)
{
    switch (status) {
    case MediaSupportStatus::Supported: return "supported";
    case MediaSupportStatus::Limited: return "limited";
    case MediaSupportStatus::Pending: return "pending";
    case MediaSupportStatus::Unsupported: return "unsupported";
    }
    return "pending";
}
QString mediaSupportLabel(MediaSupportStatus status)
{
    switch (status) {
    case MediaSupportStatus::Supported: return QStringLiteral("已支持");
    case MediaSupportStatus::Limited: return QStringLiteral("有限支持");
    case MediaSupportStatus::Pending: return QStringLiteral("待确认");
    case MediaSupportStatus::Unsupported: return QStringLiteral("不支持");
    }
    return QStringLiteral("待确认");
}
} // 命名空间 sceneforge::media
