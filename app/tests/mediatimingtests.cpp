#include "../src/platform/nativevideotiming.h"
#include "../src/media/subtitlecues.h"
#include "videofixture.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QTemporaryDir>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const QString& message) { if (!condition) throw std::runtime_error(message.toStdString()); }
QByteArray digest(const QString& path) { QFile file(path); require(file.open(QIODevice::ReadOnly), "file open"); return QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256); }
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir root; std::atomic_bool cancelled{false};
    try {
        const auto video = root.filePath(QStringLiteral("原创 视频.mp4")); QString error;
        require(writeVideoFixture(video, &error), error); const auto before = digest(video);
        const auto result = sceneforge::platform::readNativeVideoTiming(video, cancelled);
        require(result.success, result.error);
        // 系统 H.264 解码器可将 120 行补齐到 128 行；这里核验解码缓冲尺寸和精确时间范围。
        require(result.frameCount == 25 && result.width == 160 && result.height >= 120 && result.height <= 128
            && result.endTicks - result.firstTicks == 10000000 && result.gapCount == 0,
            QStringLiteral("decoded video range differs: frames %1, %2x%3, ticks %4-%5, gaps %6")
                .arg(result.frameCount).arg(result.width).arg(result.height).arg(result.firstTicks).arg(result.endTicks).arg(result.gapCount));
        cancelled.store(true); require(sceneforge::platform::readNativeVideoTiming(video, cancelled).cancelled, "video cancel"); cancelled.store(false);
        const auto invalid = root.filePath("invalid.mp4"); QFile broken(invalid); require(broken.open(QIODevice::WriteOnly), "write invalid"); broken.write("not video"); broken.close();
        require(!sceneforge::platform::readNativeVideoTiming(invalid, cancelled).success && digest(video) == before, "invalid video or original protection");
        using sceneforge::media::readSubtitleCues;
        const auto srt = QStringLiteral("1\r\n00:00:00,100 --> 00:00:00,900\r\n天亮后见。\r\n\r\n2\r\n00:00:00,800 --> 00:00:01,500\r\n再见\r\n").toUtf8();
        auto subtitles = readSubtitleCues(srt, "srt", cancelled);
        require(subtitles.success && subtitles.cues.size() == 2 && subtitles.cues[0].startMilliseconds == 100
            && subtitles.cues[1].endMilliseconds == 1500, subtitles.error);
        const QByteArray vtt("\xef\xbb\xbfWEBVTT\n\nNOTE ignored\ncomment\n\ncue-id\n00:00.100 --> 00:01.000\nHello\nworld\n");
        subtitles = readSubtitleCues(vtt, "vtt", cancelled);
        require(subtitles.success && subtitles.cues.size() == 1 && subtitles.cues[0].identifier == "cue-id"
            && subtitles.cues[0].text == "Hello\nworld", subtitles.error);
        require(readSubtitleCues("1\n00:00:00,000 --> 00:00:01,000\nTom & Jerry", "srt", cancelled).success,
            "literal ampersand was treated as markup");
        const QList<QPair<QByteArray, QString>> invalidSubtitles{
            {"1\n00:60:00,000 --> 00:60:01,000\nx", "srt"}, {"1\n00:00:02,000 --> 00:00:01,000\nx", "srt"},
            {"1\n00:00:00,000 --> 00:00:01,000\n<i>x</i>", "srt"}, {"WEBVTT\nX-TIMESTAMP-MAP=LOCAL:00:00.000,MPEGTS:900000\n\n", "vtt"},
            {"WEBVTT\n\n00:00.000 --> 00:01.000 align:start\nx", "vtt"}, {"WEBVTT\n\nSTYLE\n::cue { color: red }", "vtt"},
            {"1\n00:00:00,000 --> 00:00:01,000\n\xff", "srt"}, {"1\n00:00:00,000 --> 00:00:01,000", "srt"},
            {"1\n00:00:00,000 --> 00:00:01,000\n\xc3", "srt"}, {"1\n00:00:00,000 --> 00:00:01,000\nx &amp; y", "srt"},
            {"1\n99999999999999999999:00:00,000 --> 00:00:01,000\nx", "srt"}, {QByteArray(4 * 1024 * 1024 + 1, 'x'), "srt"}};
        for (const auto& entry : invalidSubtitles) require(!readSubtitleCues(entry.first, entry.second, cancelled).success, "invalid subtitle accepted");
        cancelled.store(true); require(!readSubtitleCues(srt, "srt", cancelled).success, "subtitle cancel");
        std::cout << "PASS decoded H264 frame range, original protection, cancellation, UTF-8 SRT/VTT and strict unsupported syntax\n"; return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
