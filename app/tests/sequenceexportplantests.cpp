#include "../src/media/sequenceexportplan.h"
#include <QCoreApplication>
#include <QUuid>
#include <iostream>
#include <source_location>
#include <stdexcept>

using namespace sceneforge;
namespace {
void require(bool condition, const QString& message, std::source_location location = std::source_location::current())
{
    if (!condition) throw std::runtime_error((QString::number(location.line()) + ": " + message).toStdString());
}
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
project::EditSequenceDraft sequence(int width = 1920, int height = 1080, media::FrameRate rate = {25, 1})
{
    project::EditSequenceDraft result;
    result.sequenceId = id(); result.versionId = id(); result.revisionId = id(); result.episodeId = id();
    result.name = QStringLiteral("导出计划样例"); result.language = QStringLiteral("中文");
    result.frameRate = rate; result.width = width; result.height = height;
    project::SequenceVideoClip clip; clip.id = id(); clip.source = {id(), QString(64, 'a'), id(), 0};
    clip.sourceRate = rate; clip.sourceFrameCount = 200; clip.sourceIn = 10; clip.sourceOut = 110; clip.startFrame = 0;
    result.videoTracks = {{id(), QStringLiteral("画面"), true, {clip}}};
    result.audioTracks = {{id(), QStringLiteral("声音"), false, {}}};
    return result;
}
void plans()
{
    QString error; media::SequenceExportPlan plan; auto s = sequence();
    media::SequenceExportOptions options; options.maximumDimension = 720; options.frameRate = {30000, 1001}; options.audioChannels = 1;
    require(media::makeSequenceExportPlan(s, options, &plan, &error), error);
    require(plan.renderSize == QSize(720, 405) && plan.encodedSize == QSize(720, 406), "odd scale padding keeps a legal H.264 frame");
    require(plan.sourceFrameCount == 100 && plan.outputFrameCount == 120, "rational rate conversion covers the full source duration");
    require(plan.audioSampleCount == 192000 && plan.audioBytes == 1536000, "source audio staging retains the original stereo mix before mono encoding");
    require(plan.sourceAudioChannels == 2 && plan.outputAudioChannels == 1, "source and output channels remain separately reported");
    require(media::sequenceExportSourceFrame(plan, s.frameRate, 0) == 0
        && media::sequenceExportSourceFrame(plan, s.frameRate, 1) == 0
        && media::sequenceExportSourceFrame(plan, s.frameRate, 119) == 99, "frame conversion uses integer rational mapping");
    require(!plan.notices.isEmpty(), "format and quality changes are reported before export");

    options.maximumDimension = 3840; options.frameRate = {24000, 1001}; options.audioChannels = 2;
    require(media::makeSequenceExportPlan(sequence(1080, 1920, {24000, 1001}), options, &plan, &error), error);
    require(plan.renderSize == QSize(1080, 1920) && plan.encodedSize == QSize(1080, 1920)
        && plan.outputFrameCount == plan.sourceFrameCount, "portrait native resolution and rate are retained");

    options.videoBitrate = 50000001;
    require(!media::makeSequenceExportPlan(s, options, &plan, &error), "reject out-of-range bitrate");
    options.videoBitrate = 8000000; options.frameRate = {120, 1};
    require(!media::makeSequenceExportPlan(s, options, &plan, &error), "reject unsupported output frame rate");
    options.frameRate = s.frameRate; options.audioChannels = 0;
    require(!media::makeSequenceExportPlan(s, options, &plan, &error), "reject invalid output channel count");
    options.audioChannels = 2; auto empty = sequence(); empty.videoTracks[0].clips.clear();
    require(!media::makeSequenceExportPlan(empty, options, &plan, &error), "reject empty sequence");
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    try { plans(); std::cout << "PASS bounded MP4 profile planning, rational frame mapping, channel and dimension constraints\n"; return 0; }
    catch (const std::exception& exception) { std::cerr << exception.what() << '\n'; return 1; }
}
