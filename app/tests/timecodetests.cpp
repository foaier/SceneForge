#include "../src/media/timecode.h"
#include "../src/project/projectcontroller.h"
#include <QCoreApplication>
#include <QSettings>
#include <QTemporaryDir>
#include <functional>
#include <iostream>
#include <limits>
#include <source_location>
#include <stdexcept>

using namespace sceneforge;
namespace {
void require(bool ok, const char* message, std::source_location at = std::source_location::current())
{ if (!ok) throw std::runtime_error(std::to_string(at.line()) + ": " + message); }
void rejects(const std::function<void()>& operation)
{
    bool rejected = false;
    try { operation(); } catch (const std::exception&) { rejected = true; }
    require(rejected, "invalid timecode accepted");
}
void knownPositions()
{
    const media::Timecode ntsc({30000, 1001}, media::TimecodeMode::Drop);
    const media::Timecode high({60000, 1001}, media::TimecodeMode::Drop);
    for (const auto& [frame, text] : std::initializer_list<std::pair<std::int64_t, const char*>>{
            {0, "00:00:00;00"}, {1799, "00:00:59;29"}, {1800, "00:01:00;02"},
            {17981, "00:09:59;29"}, {17982, "00:10:00;00"}, {107892, "01:00:00;00"},
            {2589408, "24:00:00;00"}, {2589410, "24:00:00;02"}})
        require(ntsc.format(frame) == text && ntsc.parse(text) == frame, "29.97 known boundary mismatch");
    require(high.format(3600) == "00:01:00;04" && high.parse("00:10:00;00") == 35964
        && high.parse("01:00:00;00") == 215784 && high.format(5178816) == "24:00:00;00", "59.94 known boundary mismatch");
    const media::Timecode film({24000, 1001}, media::TimecodeMode::NonDrop);
    require(film.format(86400) == "01:00:00:00" && film.parse("01:00:00:00") == 86400, "23.976 NDF treated as wall time");
    require(media::Timecode({60000, 2002}, media::TimecodeMode::Drop).format(1800) == "00:01:00;02", "equivalent rate rejected");
    for (const int rate : {1, 24, 25, 30, 60, 100, 120, 240}) {
        const media::Timecode clock({rate, 1}, media::TimecodeMode::NonDrop);
        const auto last = rate * 86400LL;
        require(clock.parse(clock.format(last)) == last && clock.parse(clock.format(rate - 1)) == rate - 1, "integer rate frame width/end mismatch");
    }
}
void labelEnumeration()
{
    // 独立按合法标签顺序计帧，覆盖每个非十整分钟的跳号，不复用生产代码的周期公式。
    for (const int nominal : {30, 60}) {
        const media::Timecode clock({nominal * 1000, 1001}, media::TimecodeMode::Drop);
        std::int64_t expected = 0;
        for (int minute = 0; minute < 20; ++minute) for (int second = 0; second < 60; ++second)
            for (int frame = 0; frame < nominal; ++frame) {
                const auto text = QString("00:%1:%2;%3").arg(minute, 2, 10, QChar('0'))
                    .arg(second, 2, 10, QChar('0')).arg(frame, 2, 10, QChar('0')).toStdString();
                if (minute % 10 && second == 0 && frame < nominal / 15) { rejects([&] { clock.parse(text); }); continue; }
                require(clock.parse(text) == expected && clock.format(expected) == text, "enumerated frame/label differs");
                ++expected;
            }
        const auto limit = media::FrameTime({nominal * 1000, 1001}).maximumFrame();
        for (std::int64_t frame = 0; frame <= limit; frame += 997)
            require(clock.parse(clock.format(frame)) == frame, "long timeline roundtrip failed");
    }
}
void invalidInputs()
{
    const media::Timecode clock({30000, 1001}, media::TimecodeMode::Drop);
    for (const auto text : {"", "0:00:00;00", "00:00:00:00", "00:01:00;00", "00:01:00;01", "00:00:00;30",
            "00:60:00;00", "00:00:60;00", "25:00:00;00", "24:00:01;00", "00:00:00;0a", "-1:00:00;00", "00:00:00;00 "})
        rejects([&] { clock.parse(text); });
    rejects([&] { clock.format(-1); });
    rejects([&] { clock.format(std::numeric_limits<std::int64_t>::max()); });
    for (const auto rate : {media::FrameRate{24000, 1001}, {30, 1}, {60, 1}, {0, 1}})
        rejects([&] { media::Timecode invalid(rate, media::TimecodeMode::Drop); });
    rejects([] { media::Timecode invalid({25, 2}, media::TimecodeMode::NonDrop); });
    rejects([] { media::Timecode invalid({25, 1}, static_cast<media::TimecodeMode>(99)); });
}
void interfaceConversion()
{
    project::ProjectController controller;
    auto value = controller.convertSequencePosition("00:01:00;02", 30000, 1001, "df", "frames");
    require(value["ok"].toBool() && value["text"] == "1800" && value["frame"].toLongLong() == 1800, "UI input conversion failed");
    value = controller.convertSequencePosition("1800", 30000, 1001, "frames", "ndf");
    require(value["ok"].toBool() && value["text"] == "00:01:00:00", "NDF label changed frame");
    for (const auto text : {"", "-1", "+1", "1.0", "1e3", "18446744073709551615", "１２"})
        require(!controller.convertSequencePosition(text, 25, 1, "frames", "ndf")["ok"].toBool(), "invalid numeric frame accepted");
    require(!controller.convertSequencePosition("00:01:00;00", 30000, 1001, "df", "frames")["error"].toString().isEmpty(), "missing user error");
    require(controller.convertSequencePosition("30", 25, 2, "frames", "frames")["ok"].toBool(), "unsupported timecode disabled frame editing");
    require(!controller.convertSequencePosition("0", 25, 1, "frames", "other")["ok"].toBool(), "unknown mode accepted");
}
}
int main(int argc, char** argv)
{
    QCoreApplication application(argc, argv); QTemporaryDir settings;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.filePath("user"));
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, settings.filePath("system"));
    try {
        knownPositions(); labelEnumeration(); invalidInputs(); interfaceConversion();
        std::cout << "Timecode known positions, independent label enumeration, invalid input and UI conversion passed.\n"; return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
