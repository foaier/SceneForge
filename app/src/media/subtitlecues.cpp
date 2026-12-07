#include "subtitlecues.h"
#include <QRegularExpression>
#include <QStringDecoder>

namespace sceneforge::media {
namespace {
qint64 timestamp(const QString& text, bool vtt)
{
    static const QRegularExpression srtTime(QStringLiteral("^(\\d{2,}):([0-5]\\d):([0-5]\\d),(\\d{3})$"));
    static const QRegularExpression vttTime(QStringLiteral("^(?:(\\d{2,}):)?([0-5]\\d):([0-5]\\d)\\.(\\d{3})$"));
    const auto match = (vtt ? vttTime : srtTime).match(text);
    if (!match.hasMatch()) return -1;
    bool ok = true;
    const auto hours = match.captured(1).isEmpty() ? 0 : match.captured(1).toLongLong(&ok);
    if (!ok || hours > 24) return -1;
    const auto value = ((hours * 60 + match.captured(2).toInt()) * 60 + match.captured(3).toInt()) * 1000 + match.captured(4).toInt();
    return value <= 86400000 ? value : -1;
}
}
SubtitleCueResult readSubtitleCues(const QByteArray& bytes, const QString& format, const std::atomic_bool& cancelled)
{
    SubtitleCueResult result;
    const auto fail = [&](const QString& message) { result.error = message; result.cues.clear(); return result; };
    if (cancelled.load()) return result;
    if (bytes.isEmpty() || bytes.size() > 4 * 1024 * 1024 || (format != "srt" && format != "vtt"))
        return fail(QStringLiteral("字幕检查支持不超过 4 MiB 的 UTF-8 SRT／WebVTT 文件。"));
    QStringDecoder decoder(QStringDecoder::Utf8, QStringConverter::Flag::Stateless);
    QString text = decoder.decode(bytes);
    if (decoder.hasError() || text.contains(QChar(0))) return fail(QStringLiteral("字幕不是有效的 UTF-8 文本，请先转换编码。"));
    if (text.startsWith(QChar(0xfeff))) text.remove(0, 1);
    text.replace("\r\n", "\n"); text.replace('\r', '\n');
    const auto lines = text.split('\n');
    const bool vtt = format == "vtt";
    qsizetype cursor = 0;
    if (vtt) {
        if (lines.isEmpty() || !(lines[0] == "WEBVTT" || lines[0].startsWith("WEBVTT ") || lines[0].startsWith("WEBVTT\t"))
            || lines[0].contains("-->")) return fail(QStringLiteral("WebVTT 文件头无效。"));
        cursor = 1;
        if (cursor < lines.size() && !lines[cursor].trimmed().isEmpty())
            return fail(QStringLiteral("暂不检查带时间映射或扩展文件头的 WebVTT，请先导出纯文本字幕。"));
    }
    while (cursor < lines.size()) {
        if (cancelled.load()) { result.cues.clear(); return result; }
        while (cursor < lines.size() && lines[cursor].trimmed().isEmpty()) ++cursor;
        if (cursor >= lines.size()) break;
        QStringList block;
        while (cursor < lines.size() && !lines[cursor].trimmed().isEmpty()) block.append(lines[cursor++]);
        if (vtt && (block[0] == "NOTE" || block[0].startsWith("NOTE ") || block[0].startsWith("NOTE\t"))) continue;
        if (vtt && (block[0] == "STYLE" || block[0] == "REGION"))
            return fail(QStringLiteral("暂不检查带 STYLE／REGION 的 WebVTT，请先导出纯文本字幕。"));
        SubtitleCue cue; cue.index = int(result.cues.size()) + 1;
        int timingLine = 0;
        if (!vtt) {
            static const QRegularExpression indexPattern(QStringLiteral("^\\d+$"));
            if (!indexPattern.match(block[0]).hasMatch()) return fail(QStringLiteral("SRT 第 %1 段缺少数字编号。").arg(cue.index));
            cue.identifier = block[0]; timingLine = 1;
        } else if (!block[0].contains("-->")) { cue.identifier = block[0]; timingLine = 1; }
        if (block.size() <= timingLine + 1) return fail(QStringLiteral("字幕第 %1 段缺少时间或正文。").arg(cue.index));
        static const QRegularExpression timingPattern(QStringLiteral("^([^\\s]+)[ \\t]+-->[ \\t]+([^\\s]+)[ \\t]*$"));
        const auto timing = timingPattern.match(block[timingLine]);
        if (!timing.hasMatch()) return fail(QStringLiteral("字幕第 %1 段时间格式无效或包含尚不支持的位置设置。").arg(cue.index));
        cue.startMilliseconds = timestamp(timing.captured(1), vtt);
        cue.endMilliseconds = timestamp(timing.captured(2), vtt);
        cue.text = block.mid(timingLine + 1).join('\n');
        if (cue.startMilliseconds < 0 || cue.endMilliseconds <= cue.startMilliseconds)
            return fail(QStringLiteral("字幕第 %1 段时间必须在 24 小时内且终点晚于起点。").arg(cue.index));
        static const QRegularExpression entityPattern(QStringLiteral("&(?:#[xX][0-9a-fA-F]+|#[0-9]+|[A-Za-z][A-Za-z0-9]*);"));
        if (cue.text.size() > 100000 || cue.text.contains('<') || cue.text.contains('>') || entityPattern.match(cue.text).hasMatch())
            return fail(QStringLiteral("字幕第 %1 段过长或包含标记／实体，当前仅检查纯文本字幕。").arg(cue.index));
        result.cues.append(cue);
        if (result.cues.size() > 10000) return fail(QStringLiteral("本次检查最多读取 10000 段字幕。"));
    }
    if (result.cues.isEmpty()) return fail(QStringLiteral("字幕没有可供对照的文本段。"));
    result.success = true; return result;
}
} // 命名空间 sceneforge::media
