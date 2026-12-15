#include "../src/media/subtitlecues.h"
#include <QCoreApplication>
#include <iostream>
#include <stdexcept>

using namespace sceneforge::media;

namespace {
void require(bool condition, const QString& message)
{
    if (!condition) throw std::runtime_error(message.toStdString());
}

void exchange()
{
    const QList<SubtitleCue> source{
        {1, {}, 0, 1250, QStringLiteral("你好，世界。\n第二行")},
        {2, QStringLiteral("cue-2"), 3599999, 3600250, QStringLiteral("At one hour.")}
    };
    QByteArray bytes; QString error;
    require(writeSubtitleCues(source, QStringLiteral("srt"), &bytes, &error), error);
    require(bytes.contains("00:00:00,000 --> 00:00:01,250") && bytes.contains("01:00:00,250"),
            QStringLiteral("SRT time formatting is not millisecond accurate."));
    std::atomic_bool cancelled{false};
    const auto parsed = readSubtitleCues(bytes, QStringLiteral("srt"), cancelled);
    require(parsed.success && parsed.cues.size() == 2 && parsed.cues[0].text == source[0].text
        && parsed.cues[0].startMilliseconds == source[0].startMilliseconds
        && parsed.cues[1].endMilliseconds == source[1].endMilliseconds,
        QStringLiteral("SRT text/time round trip changed cue data."));

    require(writeSubtitleCues(source, QStringLiteral("vtt"), &bytes, &error), error);
    require(bytes.startsWith("WEBVTT\n\n") && bytes.contains("00:00:00.000 --> 00:00:01.250")
        && bytes.contains("01:00:00.250"), QStringLiteral("WebVTT header/time formatting is invalid."));
    const auto vtt = readSubtitleCues(bytes, QStringLiteral("vtt"), cancelled);
    require(vtt.success && vtt.cues.size() == 2 && vtt.cues[0].text == source[0].text
        && vtt.cues[1].startMilliseconds == source[1].startMilliseconds
        && vtt.cues[1].identifier == source[1].identifier,
        QStringLiteral("WebVTT text/time round trip changed cue data."));
}

void rejectsLossyOrInvalidData()
{
    QString error; QByteArray bytes("sentinel");
    require(!writeSubtitleCues({{1, {}, 0, 1000, QStringLiteral("<b>bold</b>")}}, "srt", &bytes, &error)
        && !error.isEmpty() && bytes == "sentinel", QStringLiteral("Unsupported markup was silently flattened."));
    require(!writeSubtitleCues({{1, {}, 1000, 1000, QStringLiteral("invalid")}}, "vtt", &bytes, &error)
        && bytes == "sentinel", QStringLiteral("Invalid cue was written."));
    require(!writeSubtitleCues({}, "srt", &bytes, &error), QStringLiteral("Empty subtitle was exported."));
    std::atomic_bool cancelled{false};
    require(!readSubtitleCues("WEBVTT\n\nSTYLE\n::cue { color: red }\n\n", "vtt", cancelled).success,
        QStringLiteral("Unsupported WebVTT styling was accepted."));
    cancelled.store(true);
    require(!readSubtitleCues("1\n00:00:00,000 --> 00:00:01,000\ntext\n", "srt", cancelled).success,
        QStringLiteral("Cancelled subtitle parsing returned success."));
}
}

int main(int argc, char** argv)
{
    QCoreApplication application(argc, argv);
    try {
        exchange(); rejectsLossyOrInvalidData();
        std::cout << "PASS SRT/WebVTT millisecond round trips, Unicode and line breaks; lossy/invalid exports rejected\n";
        return 0;
    } catch (const std::exception& exception) {
        std::cerr << exception.what() << '\n'; return 1;
    }
}
