#include "../src/project/projectcontroller.h"
#include "../src/media/subtitlecues.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSettings>
#include <QTemporaryDir>
#include <QUrl>
#include <iostream>
#include <stdexcept>

using namespace sceneforge::project;

namespace {
void require(bool condition, const QString& message)
{
    if (!condition) throw std::runtime_error(message.toStdString());
}

QVariantMap track(ProjectController& controller)
{
    require(controller.subtitleTracks().size() == 1, QStringLiteral("Expected one subtitle track."));
    return controller.subtitleTracks().first().toMap();
}

void exchangeWorkflow()
{
    QTemporaryDir root; require(root.isValid(), QStringLiteral("Test directory unavailable."));
    ProjectController controller;
    require(controller.setLibraryRoot(root.path())
        && controller.createProject(QStringLiteral("字幕交换验收"), {}, QStringLiteral("series")), controller.errorMessage());

    require(controller.createSubtitleTrack(QStringLiteral("English")), controller.errorMessage());
    const auto emptyTrack = track(controller);
    const QString trackId = emptyTrack.value("id").toString();
    const QVariantMap cue{{"text", QStringLiteral("Second line")}, {"startMilliseconds", 2000}, {"endMilliseconds", 3000},
        {"speakerLabel", QStringLiteral("Narrator")}, {"kind", QStringLiteral("transcript")}};
    require(controller.createSubtitleSegment(controller.subtitleTrackSnapshot(trackId), cue), controller.errorMessage());
    auto values = track(controller).value("segments").toList();
    const auto secondId = values.first().toMap().value("id").toString();

    const QString srtPath = root.filePath(QStringLiteral("captions.srt"));
    {
        QFile file(srtPath); require(file.open(QIODevice::WriteOnly), file.errorString());
        const QByteArray source = "1\r\n00:00:00,000 --> 00:00:01,000\r\nFirst line\r\n";
        require(file.write(source) == source.size(), file.errorString());
    }
    require(controller.importSubtitleTrack(QUrl::fromLocalFile(srtPath).toString(), QStringLiteral("English"), QStringLiteral("srt")), controller.errorMessage());
    require(controller.subtitleTracks().size() == 2, QStringLiteral("SRT import replaced another track."));
    const auto importedTrack = controller.subtitleTracks().last().toMap();
    const auto importedCues = importedTrack.value("segments").toList();
    require(importedCues.size() == 1 && importedCues.first().toMap().value("independent").toBool()
        && importedCues.first().toMap().value("dialogueId").toString().isEmpty()
        && importedCues.first().toMap().value("candidateId").toString().isEmpty(),
        QStringLiteral("Imported subtitle guessed a dialogue or recording source."));

    auto baseline = controller.subtitleTrackSnapshot(trackId);
    require(controller.splitSubtitleSegment(baseline, secondId, 2500, QStringLiteral("Second"), QStringLiteral("line")),
        controller.errorMessage());
    baseline = controller.subtitleTrackSnapshot(trackId);
    auto cues = baseline.value("track").toMap().value("segments").toList();
    require(cues.size() == 2 && cues[0].toMap().value("endMilliseconds") == 2500
        && cues[1].toMap().value("startMilliseconds") == 2500, QStringLiteral("Split did not keep an exact contiguous boundary."));
    const auto firstSplitId = cues[0].toMap().value("id").toString();
    require(controller.mergeSubtitleWithNext(baseline, firstSplitId, QStringLiteral("Second line")), controller.errorMessage());
    baseline = controller.subtitleTrackSnapshot(trackId);
    cues = baseline.value("track").toMap().value("segments").toList();
    require(cues.size() == 1 && cues[0].toMap().value("endMilliseconds") == 3000
        && cues[0].toMap().value("speaker") == "Narrator" && cues[0].toMap().value("kind") == "transcript",
        QStringLiteral("Merge lost time range, speaker, or subtitle use."));

    const QString vttPath = root.filePath(QStringLiteral("captions.vtt"));
    require(controller.exportSubtitleTrack(trackId, QUrl::fromLocalFile(vttPath).toString(), QStringLiteral("vtt")), controller.errorMessage());
    QFile vttFile(vttPath); require(vttFile.open(QIODevice::ReadOnly), vttFile.errorString());
    std::atomic_bool cancelled{false};
    const auto roundTrip = sceneforge::media::readSubtitleCues(vttFile.readAll(), QStringLiteral("vtt"), cancelled);
    require(roundTrip.success && roundTrip.cues.size() == 1 && roundTrip.cues.first().text == "Second line"
        && roundTrip.cues.first().startMilliseconds == 2000 && roundTrip.cues.first().endMilliseconds == 3000,
        QStringLiteral("WebVTT export changed the independent subtitle."));

    const auto projectPath = controller.currentProjectPath();
    require(controller.closeProject() && controller.openProject(projectPath), controller.errorMessage());
    values = controller.subtitleTrackSnapshot(trackId).value("track").toMap().value("segments").toList();
    require(values.size() == 1 && values[0].toMap().value("speaker") == "Narrator"
        && values[0].toMap().value("kind") == "transcript", QStringLiteral("Subtitle metadata did not survive reopen."));

    const auto unsupportedPath = root.filePath(QStringLiteral("invalid.srt"));
    { QFile file(unsupportedPath); require(file.open(QIODevice::WriteOnly), file.errorString()); file.write("invalid\n"); }
    const auto before = controller.subtitleTracks();
    require(!controller.importSubtitleTrack(unsupportedPath, QStringLiteral("English"), QStringLiteral("srt"))
        && controller.subtitleTracks() == before, QStringLiteral("Malformed import changed existing project data."));
}
}

int main(int argc, char** argv)
{
    QCoreApplication application(argc, argv);
    QTemporaryDir settings;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    QCoreApplication::setOrganizationName(QStringLiteral("SceneForgeTests"));
    QCoreApplication::setApplicationName(QStringLiteral("SubtitleTrackExchangeTests"));
    try {
        exchangeWorkflow();
        std::cout << "PASS independent subtitle track create/import/edit/split/merge/export/reopen; malformed input preserves the project\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n'; return 1;
    }
}
