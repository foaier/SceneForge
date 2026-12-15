#include "subtitlecues.h"
#include <QRegularExpression>
#include <QStringDecoder>
#include <QStringList>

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
QString subtitleCueTimestamp(qint64 milliseconds, const QString& format)
{
    if (milliseconds < 0 || milliseconds > 86400000 || (format != "srt" && format != "vtt")) return {};
    const qint64 hours = milliseconds / 3600000;
    const qint64 minutes = (milliseconds / 60000) % 60;
    const qint64 seconds = (milliseconds / 1000) % 60;
    const qint64 millis = milliseconds % 1000;
    const auto two = [](qint64 value) { return QStringLiteral("%1").arg(value, 2, 10, QLatin1Char('0')); };
    const auto stamp = two(hours) + QLatin1Char(':') + two(minutes) + QLatin1Char(':') + two(seconds)
        + (format == "srt" ? QLatin1Char(',') : QLatin1Char('.')) + QStringLiteral("%1").arg(millis, 3, 10, QLatin1Char('0'));
    return stamp;
}

bool writeSubtitleCues(const QList<SubtitleCue>& cues, const QString& format, QByteArray* bytes, QString* error)
{
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    if (!bytes || (format != "srt" && format != "vtt") || cues.isEmpty() || cues.size() > 10000)
        return fail(QStringLiteral("字幕导出需要 1 至 10000 段有效的 SRT 或 WebVTT。"));
    static const QRegularExpression entityPattern(QStringLiteral("&(?:#[xX][0-9a-fA-F]+|#[0-9]+|[A-Za-z][A-Za-z0-9]*);"));
    QStringList output;
    if (format == "vtt") { output.append(QStringLiteral("WEBVTT")); output.append(QString{}); }
    for (qsizetype i = 0; i < cues.size(); ++i) {
        const auto& cue = cues[i];
        if (cue.startMilliseconds < 0 || cue.endMilliseconds <= cue.startMilliseconds || cue.endMilliseconds > 86400000
            || cue.identifier.size() > 500 || cue.identifier.contains(QChar('\n')) || cue.identifier.contains(QChar('\r'))
            || cue.text.isEmpty() || cue.text.size() > 100000 || cue.text.contains(QChar(0))
            || cue.text.contains('<') || cue.text.contains('>') || entityPattern.match(cue.text).hasMatch())
            return fail(QStringLiteral("第 %1 段包含无效时间或当前纯文本交换不支持的标记/实体；未生成文件。").arg(i + 1));
        const QString identifier = format == "srt" ? QString::number(i + 1) : cue.identifier;
        if (!identifier.isEmpty()) output.append(identifier);
        output.append(subtitleCueTimestamp(cue.startMilliseconds, format) + QStringLiteral(" --> ")
            + subtitleCueTimestamp(cue.endMilliseconds, format));
        QString normalizedText = cue.text;
        normalizedText.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
        normalizedText.replace(QLatin1Char('\r'), QLatin1Char('\n'));
        output.append(normalizedText);
        output.append(QString{});
    }
    const QByteArray encoded = output.join(QLatin1Char('\n')).toUtf8();
    if (encoded.size() > 4 * 1024 * 1024) return fail(QStringLiteral("字幕导出超过 4 MiB 限制。"));
    *bytes = encoded;
    if (error) error->clear();
    return true;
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
        if (cue.identifier.size() > 500) return fail(QStringLiteral("字幕第 %1 段标识超过 500 字符。").arg(cue.index));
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
