#include "../src/project/sequencesubtitlestylecodec.h"
#include "../src/media/sequencesubtitlerender.h"
#include <QGuiApplication>
#include <QFontDatabase>
#include <QImage>
#include <QJsonArray>
#include <QUuid>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace sceneforge;
namespace {
void require(bool ok,const QString& message) { if (!ok) throw std::runtime_error(message.toStdString()); }
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
media::SequenceVideoFrame blank(qint64 position)
{
    media::SequenceVideoFrame frame{position,200,100,QByteArray(200*100*8,0)};
    QImage image(reinterpret_cast<uchar*>(frame.rgba64.data()),200,100,200*8,QImage::Format_RGBA64);
    image.fill(Qt::black); return frame;
}
QRgba64 pixel(const media::SequenceVideoFrame& frame,int x,int y)
{
    const QImage image(reinterpret_cast<const uchar*>(frame.rgba64.constData()),200,100,200*8,QImage::Format_RGBA64);
    return reinterpret_cast<const QRgba64*>(image.constScanLine(y))[x];
}
media::SequenceSubtitleOverlay overlay()
{
    media::SequenceSubtitleOverlay result; result.bindingId = id();
    result.style.x = .1; result.style.y = .2; result.style.width = .6; result.style.height = .5;
    result.style.fontSize = .1; result.style.background = "#FFFF0000"; result.style.color = "#00000000";
    result.cues.append({id(),QStringLiteral("字幕 <原文>"),0,96000,0}); return result;
}
void styles()
{
    QString error; auto value = overlay().style;
    value.animation = project::defaultGraphicAnimation();
    value.animation->parameters["opacity"].keys = {{{0,1},1,"linear"},{{2,1},0,"linear"}};
    require(project::readSequenceSubtitleStyle(project::sequenceSubtitleStyleJson(value)) == value,"style roundtrip");
    for (int change = 0; change < 7; ++change) {
        auto data = project::sequenceSubtitleStyleJson(value);
        if (change == 0) data["x"] = "0.2";
        if (change == 1) data.remove("background");
        if (change == 2) data["unknown"] = true;
        if (change == 3) data["color"] = "#ffffffff";
        if (change == 4) data["height"] = 0;
        if (change == 5) data["fontFamily"] = "   ";
        if (change == 6) data["bold"] = 1;
        bool rejected = false;
        try { project::readSequenceSubtitleStyle(data); } catch (const std::exception&) { rejected = true; }
        require(rejected,"invalid style accepted");
    }
    value.animation->offset = {1,1}; value.enabled = false;
    require(!project::validateSequenceSubtitleStyle(value,&error),"disabled style accepted hidden time offset");
    value.animation.reset(); value.fontSize = std::numeric_limits<double>::quiet_NaN();
    require(!project::validateSequenceSubtitleStyle(value,&error),"NaN style");
    require(project::defaultSequenceSubtitleStyle(1).y < project::defaultSequenceSubtitleStyle(0).y,"default subtitle order");
    std::cout << "PASS style strict codec, bounds, disabled validation and deterministic defaults\n";
}
void frames()
{
    QString error; auto layer = overlay();
    layer.style.animation = project::defaultGraphicAnimation();
    layer.style.animation->parameters["opacity"].keys = {{{0,1},1,"linear"},{{2,1},0,"linear"}};
    auto frame = blank(25);
    require(media::compositeSequenceSubtitles({layer},{25,1},&frame,&error),error);
    require(pixel(frame,25,25).red() == 32768 && pixel(frame,19,25).red() == 0,"middle alpha or background bounds");
    auto cropped = layer; cropped.cues[0].firstSample = 48000; cropped.cues[0].contentOffsetSamples = 48000;
    auto cropFrame = blank(25); require(media::compositeSequenceSubtitles({cropped},{25,1},&cropFrame,&error),error);
    require(cropFrame.rgba64 == frame.rgba64,"cropping restarted subtitle animation");
    cropped.cues[0].firstSample += 48000; cropped.cues[0].endSample += 48000;
    cropFrame = blank(50); require(media::compositeSequenceSubtitles({cropped},{25,1},&cropFrame,&error),error);
    require(cropFrame.rgba64 == frame.rgba64,"moving changed subtitle phase");
    layer.style.animation->enabled = false; frame = blank(25);
    require(media::compositeSequenceSubtitles({layer},{25,1},&frame,&error) && pixel(frame,25,25).red() == 65535,"disabled animation restoration");
    layer.style.animation->enabled = true;
    layer.style.animation->parameters["offsetX"].keys = {{{0,1},0,"linear"},{{2,1},.4,"linear"}};
    frame = blank(25);
    require(media::compositeSequenceSubtitles({layer},{25,1},&frame,&error) && pixel(frame,25,25).red() == 0
        && pixel(frame,65,25).red() == 32768,"actual subtitle position interpolation");
    layer.style.animation.reset(); layer.cues[0].firstSample = 48; layer.cues[0].endSample = 48000;
    for (qint64 position : {0,1,25}) {
        frame = blank(position); const auto original = frame.rgba64;
        require(media::compositeSequenceSubtitles({layer},{25,1},&frame,&error),error);
        require((frame.rgba64 == original) == (position != 1),"half-open subtitle boundaries rounded to wrong frame");
    }
    layer.cues[0].firstSample = 0; layer.style.color = "#FFFFFFFF"; layer.style.background = "#00000000";
    frame = blank(1); const auto black = frame.rgba64;
    require(media::compositeSequenceSubtitles({layer},{24000,1001},&frame,&error) && frame.rgba64 != black,"actual Unicode text was not rendered");
    auto invalid = layer; invalid.bindingId = id(); invalid.style.fontFamily = "missing-test-font-183c7e";
    const auto before = frame.rgba64;
    require(!media::compositeSequenceSubtitles({layer,invalid},{25,1},&frame,&error) && frame.rgba64 == before,"failed later overlay changed caller pixels");
    invalid.bindingId = id(); invalid.style.fontFamily.clear(); invalid.cues[0].endSample = 86400LL*48000+1;
    require(!media::compositeSequenceSubtitles({invalid},{25,1},&frame,&error) && frame.rgba64 == before,"invalid time changed output");
    std::cout << "PASS real RGBA64 text/background, intermediate pose, precise half-open intervals, crop/move phase and atomic failure\n";
}
}
int main(int argc,char** argv)
{
    QGuiApplication application(argc,argv);
    try { styles(); frames(); return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
