#include "mediacompatibility.h"
#include "videoproxyplan.h"
#include <QJsonArray>
#include <QMap>

namespace sceneforge::media {
namespace {
QString knownText(const QString& text)
{
    return text.isEmpty() || text == "unknown" || text == "unspecified" || text == "reserved" ? QStringLiteral("未知") : text;
}
QString positive(int value, const QString& unit = {})
{ return value > 0 ? QString::number(value) + unit : QStringLiteral("未知"); }
}
QVariantMap describeMediaCompatibility(const DecodedStreamProbe& probe, const project::SequenceFormat& target)
{
    const auto assessment = assessMediaCompatibility(probe, target);
    QVariantList facts;
    const auto fact = [&](const QString& key, const QString& label, const QString& value) {
        facts.append(QVariantMap{{"key", key}, {"label", label}, {"value", value}, {"known", value != QStringLiteral("未知")}});
    };
    DecodedStreamProbe checked; QString error;
    const bool valid = readDecodedProbe(decodedProbeJson(probe), &checked, &error);
    if (valid) {
        fact("container", QStringLiteral("实际容器"), knownText(probe.attributes["container"].toString()));
        fact("codec", QStringLiteral("实际解码格式"), knownText(probe.attributes["codec"].toString()));
        fact("type", QStringLiteral("媒体类型"), probe.mediaType == "video" ? QStringLiteral("视频") : QStringLiteral("声音"));
        fact("streamIndex", QStringLiteral("选定媒体流"), QString::number(probe.streamIndex));
        fact("fileSize", QStringLiteral("原件文件大小"), QStringLiteral("%1 字节").arg(probe.fileSize));
        QString duration = QStringLiteral("未知");
        if (probe.mediaType == "audio") duration = QStringLiteral("%1 秒（%2 个实际采样／%3 Hz）")
            .arg(double(probe.sampleCount) / probe.sampleRate, 0, 'f', 6).arg(probe.sampleCount).arg(probe.sampleRate);
        else if (probe.timestampsKnown && probe.endKnown) duration = QStringLiteral("%1 秒（实际时间戳）")
            .arg((double(probe.endTimestamp) - double(probe.firstTimestamp)) * probe.timeBaseNumerator / probe.timeBaseDenominator, 0, 'f', 6);
        fact("duration", QStringLiteral("实际时长"), duration);
        fact("timing", QStringLiteral("时间连续性"), !probe.timestampsKnown ? QStringLiteral("未知")
            : probe.continuous ? QStringLiteral("已核验连续") : QStringLiteral("存在不连续"));
        if (probe.mediaType == "video") {
            const auto video = probe.attributes["video"].toObject();
            fact("dimensions", QStringLiteral("实际尺寸"), QStringLiteral("%1×%2").arg(probe.width).arg(probe.height));
            fact("frameCount", QStringLiteral("实际解码帧数"), QString::number(probe.frameCount));
            fact("frameRate", QStringLiteral("帧率"), probe.frameRate.numerator > 0 ? QStringLiteral("%1/%2 帧/秒 · %3")
                .arg(probe.frameRate.numerator).arg(probe.frameRate.denominator)
                .arg(probe.constantFrameRate ? QStringLiteral("已核验固定帧率") : QStringLiteral("未核实固定帧率")) : QStringLiteral("未知"));
            fact("scan", QStringLiteral("扫描方式"), probe.progressive ? QStringLiteral("逐行") : QStringLiteral("隔行"));
            fact("pixelFormat", QStringLiteral("像素格式"), knownText(video["pixelFormat"].toString()));
            fact("bitDepth", QStringLiteral("位深"), positive(video["bitDepth"].toInt(), QStringLiteral(" 位")));
            fact("colorSpace", QStringLiteral("色彩矩阵"), knownText(video["colorSpace"].toString()));
            fact("colorPrimaries", QStringLiteral("色彩原色"), knownText(video["colorPrimaries"].toString()));
            fact("colorTransfer", QStringLiteral("传递函数／动态范围"), knownText(video["colorTransfer"].toString()));
            fact("colorRange", QStringLiteral("色彩范围"), knownText(video["colorRange"].toString()));
            fact("chromaLocation", QStringLiteral("色度采样位置"), knownText(video["chromaLocation"].toString()));
            fact("pixelAspect", QStringLiteral("像素显示比例"), video["aspectNumerator"].toInt() > 0 && video["aspectDenominator"].toInt() > 0
                ? QStringLiteral("%1:%2").arg(video["aspectNumerator"].toInt()).arg(video["aspectDenominator"].toInt()) : QStringLiteral("未知"));
            fact("orientation", QStringLiteral("文件方向"), !video["displayMatrixPresent"].isBool() ? QStringLiteral("未知")
                : video["displayMatrixPresent"].toBool() ? QStringLiteral("带方向矩阵，见处理限制") : QStringLiteral("未声明方向变换"));
        } else {
            const auto audio = probe.attributes["audio"].toObject();
            fact("sampleRate", QStringLiteral("实际采样率"), positive(probe.sampleRate, " Hz"));
            fact("channels", QStringLiteral("实际声道数"), positive(probe.channels));
            fact("channelLayout", QStringLiteral("解码声道布局"), knownText(audio["channelLayout"].toString()));
            fact("sampleFormat", QStringLiteral("解码采样格式"), knownText(audio["sampleFormat"].toString()));
            fact("bitDepth", QStringLiteral("原始有效位深"), QStringLiteral("未知"));
        }
    } else fact("actual", QStringLiteral("实际媒体属性"), QStringLiteral("未知"));
    const auto operation = [](const QString& key, const QString& label, MediaSupportStatus status, const QString& description) {
        return QVariantMap{{"key", key}, {"label", label}, {"status", mediaSupportKey(status)},
            {"statusLabel", mediaSupportLabel(status)}, {"description", description},
            {"allowed", status == MediaSupportStatus::Supported || status == MediaSupportStatus::Limited},
            {"requiresConfirmation", status == MediaSupportStatus::Limited}};
    };
    const auto details = (assessment.reasons + assessment.adaptations).join('\n');
    VideoProxyPlan proxyPlan;
    const auto proxyStatus = valid && probe.mediaType == "video"
        ? (makeVideoProxyPlan(probe, 640, &proxyPlan, nullptr) ? MediaSupportStatus::Limited
            : assessment.status == MediaSupportStatus::Pending ? MediaSupportStatus::Pending : MediaSupportStatus::Unsupported)
        : MediaSupportStatus::Unsupported;
    QVariantList operations{
        operation("inspect", QStringLiteral("选定流实际属性核验"), valid ? MediaSupportStatus::Supported : MediaSupportStatus::Pending,
            QStringLiteral("本次结果只适用于所选原件和媒体流；其他流须分别核验。")),
        operation("edit", QStringLiteral("加入当前版本并剪辑"), assessment.status, details),
        operation("preview", QStringLiteral("当前音画预览"), assessment.status, details),
        operation("proxy", QStringLiteral("视频代理生成／登记／重连"), proxyStatus,
            QStringLiteral("已核验的视频可在“视频代理”中确认生成方案；仅缩小画面并保留帧率和色彩，单件最多 2 GiB，目录最多 8 GiB。声音和字幕仍引用原件。")),
        operation("proxyPreview", QStringLiteral("代理预览与原件切换"), proxyStatus,
            QStringLiteral("音画预览中可选择已核验代理，或停止后用相同区间切回原件。代理缺失、失效或原件无法核验时停止代理预览，不静默替换来源。")),
        operation("export", QStringLiteral("成片输出／批量转换"), MediaSupportStatus::Unsupported, QStringLiteral("当前尚未交付；可预览不代表已验证输出或无损交付。"))};
    return {{"status", mediaSupportKey(assessment.status)}, {"statusLabel", mediaSupportLabel(assessment.status)},
        {"canProcess", assessment.canProcess()}, {"requiresConfirmation", assessment.status == MediaSupportStatus::Limited},
        {"facts", facts}, {"operations", operations}, {"reasons", assessment.reasons}, {"adaptations", assessment.adaptations},
        {"description", details}, {"sha256", valid ? probe.sha256 : QString()}, {"probeRevisionId", valid ? probe.revisionId : QString()}};
}
QVariantList describeMediaStreams(const MediaStreamInventory& inventory)
{
    QVariantList rows;
    const QMap<QString, QString> labels{{"video", QStringLiteral("视频")}, {"audio", QStringLiteral("声音")},
        {"subtitle", QStringLiteral("字幕")}, {"attachment", QStringLiteral("附件")}, {"data", QStringLiteral("数据")}, {"unknown", QStringLiteral("未知类型")}};
    for (const auto& stream : inventory.streams) {
        QStringList description{QStringLiteral("容器申报格式：%1；不是完整解码结果。").arg(stream.codec)};
        if (stream.width > 0 && stream.height > 0) description.append(QStringLiteral("申报尺寸 %1×%2").arg(stream.width).arg(stream.height));
        if (stream.sampleRate > 0) description.append(QStringLiteral("申报采样率 %1 Hz，声道 %2").arg(stream.sampleRate).arg(positive(stream.channels)));
        if (stream.durationTicks >= 0 && stream.timeBaseNumerator > 0)
            description.append(QStringLiteral("申报时长 %1 秒").arg(double(stream.durationTicks) * stream.timeBaseNumerator / stream.timeBaseDenominator, 0, 'f', 6));
        else description.append(QStringLiteral("申报时长未知"));
        description.append(QStringLiteral("语言：%1").arg(knownText(stream.language)));
        if (stream.attachedPicture) description.append(QStringLiteral("这是封面，不是连续视频。"));
        const bool canInspect = stream.decoderAvailable && !stream.attachedPicture && (stream.type == "video" || stream.type == "audio");
        if (!stream.decoderAvailable) description.append(QStringLiteral("当前没有此流的解码器；请另存兼容格式副本。"));
        if (stream.type == "subtitle") description.append(QStringLiteral("已识别内嵌字幕，当前不支持直接提取；可另存字幕文件后处理。"));
        rows.append(QVariantMap{{"index", stream.index}, {"type", stream.type}, {"codec", stream.codec}, {"canInspect", canInspect},
            {"label", QStringLiteral("流 %1 · %2 · %3%4").arg(stream.index).arg(labels.value(stream.type, QStringLiteral("未知类型")), stream.codec,
                stream.attachedPicture ? QStringLiteral(" · 封面") : QString())},
            {"description", description.join('\n')}, {"status", canInspect ? "pending" : "unsupported"},
            {"statusLabel", canInspect ? QStringLiteral("待实际核验") : QStringLiteral("不支持此流的处理")}});
    }
    return rows;
}
} // 命名空间 sceneforge::media
