#include "../src/media/dialoguemediacheckcontroller.h"
#include "../src/media/dialogueaudiocontroller.h"
#include "../src/media/verifiedmediasnapshot.h"
#include "../src/project/projectcontroller.h"
#include "../src/project/shotmediaasset.h"
#include "videofixture.h"
#include "wavefixture.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <functional>
#include <iostream>
#include <stdexcept>

using namespace sceneforge;
namespace {
void require(bool ok, const QString& message) { if (!ok) throw std::runtime_error(message.toStdString()); }
void waitFor(const std::function<bool()>& done)
{
    QElapsedTimer timer; timer.start();
    while (!done() && timer.elapsed() < 15000) { QEventLoop loop; QTimer::singleShot(5, &loop, &QEventLoop::quit); loop.exec(); }
    require(done(), "async deadline");
}
QString id(const QVariantList& list) { return list.first().toMap().value("id").toString(); }
bool hasRule(const QVariantMap& report, const QString& rule)
{
    for (const auto& value : report.value("findings").toList()) if (value.toMap().value("rule") == rule) return true;
    return false;
}
QByteArray read(const QString& path) { QFile file(path); require(file.open(QIODevice::ReadOnly), file.errorString()); return file.readAll(); }
void write(const QString& path, const QByteArray& bytes) { QFile file(path); require(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(), "file write"); }
void verifyWorkflow(const QString& root)
{
    QString error; const auto video = QDir(root).filePath(QStringLiteral("原创 视频.mp4"));
    const auto wav = QDir(root).filePath("recording.wav"), sub = QDir(root).filePath("line.srt");
    require(writeVideoFixture(video, &error) && writeSilentWave(wav), error);
    write(sub, QStringLiteral("1\n00:00:00,100 --> 00:00:00,900\n天亮后见。\n\n2\n00:00:00,800 --> 00:00:01,500\n错字\n\n3\n00:00:02,000 --> 00:00:03,000\nBye\n").toUtf8());
    const auto originalVideo = read(video), originalWav = read(wav), originalSub = read(sub);
    project::ProjectController c; media::DialogueAudioController recordings(&c); media::DialogueMediaCheckController check(&c);
    require(c.setLibraryRoot(QDir(root).filePath("library")) && c.createProject("Media check", {}, "series") && c.createScene(), c.errorMessage());
    require(c.createShot(id(c.scenes())), c.errorMessage()); const auto shot = id(c.shots());
    require(c.saveDialogueLine(c.newDialogueSnapshot(), {{"text", "天亮后见。"}, {"language", "中文"},
        {"speakerKind", "narration"}, {"characterId", ""}, {"delivery", QVariantMap{}}}), c.errorMessage());
    const auto line = id(c.dialogueLines());
    require(recordings.importRecording(line, QUrl::fromLocalFile(wav), "Original", "Self", "unknown", {}), recordings.message());
    waitFor([&] { return !recordings.busy(); }); require(recordings.status() == "completed", recordings.message());
    const auto candidate = id(c.dialogueAudioSnapshot(line).value("candidates").toList());
    require(!check.start(line, candidate, {}, {}, false), "missing picture accepted");
    require(c.editDialogueAudio(c.dialogueAudioSnapshot(line), candidate, {{"shotId", shot}, {"placementSeconds", 0.1}}), c.errorMessage());
    require(c.importShotMediaAsset(shot, "video", QUrl::fromLocalFile(video), "video_reference")
        && c.importShotMediaAsset(shot, "subtitle", QUrl::fromLocalFile(sub), "subtitle_reference"), c.errorMessage());
    QString videoId, subtitleId, storedVideo, storedSubtitle;
    for (const auto& value : c.mediaAssets()) {
        const auto asset = value.toMap();
        if (asset.value("mediaType") == "video") { videoId = asset.value("id").toString(); storedVideo = QDir(c.currentProjectPath()).filePath(asset.value("relativePath").toString()); }
        if (asset.value("mediaType") == "subtitle") { subtitleId = asset.value("id").toString(); storedSubtitle = QDir(c.currentProjectPath()).filePath(asset.value("relativePath").toString()); }
    }
    require(!check.start(line, candidate, videoId, subtitleId, false), "unconfirmed subtitle language/origin accepted");
    const auto before = c.dialogueAudioSnapshot(line);
    const auto originalShots = c.shots();
    require(check.start(line, candidate, videoId, subtitleId, true), check.message());
    require(c.audioIoBusy() && !c.closeProject() && !c.importShotMediaAsset(shot, "video", QUrl::fromLocalFile(video), "picture")
        && !c.setShotMediaAsset(shot, videoId, "video_reference", false), "missing media IO guards");
    waitFor([&] { return !check.busy(); }); require(!check.report().isEmpty(), check.message());
    require(check.report().value("frameCount").toInt() == 25 && check.report().value("videoDurationTicks").toLongLong() == 10000000
        && !hasRule(check.report(), "outside_video") && check.comparison().isEmpty(), "wrong measured range or inferred subtitle association");
    require(!check.compareSubtitle(1, false) && check.compareSubtitle(1, true), "explicit cue selection required");
    require(!hasRule(check.comparison(), "subtitle_text") && !hasRule(check.comparison(), "subtitle_coverage")
        && hasRule(check.comparison(), "subtitle_overlap"), "cue range/text check");
    require(check.compareSubtitle(3, true) && hasRule(check.comparison(), "subtitle_no_overlap")
        && hasRule(check.comparison(), "subtitle_text") && hasRule(check.comparison(), "subtitle_outside_video"), "outside subtitle rules");
    require(!check.compareSubtitle(99, true) && check.comparison().isEmpty(), "invalid cue retained comparison");
    require(c.dialogueAudioSnapshot(line) == before && c.shots() == originalShots, "read-only check modified project");
    require(c.editDialogueAudio(c.dialogueAudioSnapshot(line), candidate, {{"placementSeconds", 0.3}}), c.errorMessage());
    require(check.report().isEmpty(), "stale placement report retained");
    require(check.start(line, candidate, videoId, {}, false), check.message()); waitFor([&] { return !check.busy(); });
    require(hasRule(check.report(), "outside_video") && check.report().value("cues").toList().isEmpty(), "audio beyond actual video");
    auto changed = originalVideo; changed[changed.size() / 2] ^= 1; write(storedVideo, changed);
    require(check.start(line, candidate, videoId, {}, false), check.message()); waitFor([&] { return !check.busy(); });
    require(check.report().isEmpty() && check.message().contains("不一致"), "same-size video tampering accepted"); write(storedVideo, originalVideo);
    auto changedSubtitle = originalSub; changedSubtitle[changedSubtitle.size() - 2] ^= 1; write(storedSubtitle, changedSubtitle);
    require(check.start(line, candidate, videoId, subtitleId, true), check.message()); waitFor([&] { return !check.busy(); });
    require(check.report().isEmpty() && check.message().contains("不一致"), "same-size subtitle tampering accepted"); write(storedSubtitle, originalSub);
    require(check.start(line, candidate, videoId, subtitleId, true), check.message()); check.cancel();
    waitFor([&] { return !check.busy(); }); require(check.report().isEmpty() && !c.audioIoBusy(), "cancel published result or leaked IO lock");
    const auto episode = c.currentEpisodeId(); require(c.createEpisode("Second"), c.errorMessage()); const auto other = c.currentEpisodeId();
    require(c.selectEpisode(episode) && check.start(line, candidate, videoId, {}, false) && c.selectEpisode(other), c.errorMessage() + check.message());
    waitFor([&] { return !check.busy(); }); require(check.report().isEmpty(), "late previous episode result");
    require(c.selectEpisode(episode) && c.setShotMediaAsset(shot, videoId, "video_reference", false), c.errorMessage());
    require(!check.start(line, candidate, videoId, {}, false), "unlinked video accepted");
    require(read(video) == originalVideo && read(wav) == originalWav && read(sub) == originalSub
        && read(storedVideo) == originalVideo && read(storedSubtitle) == originalSub, "original files changed");
    std::cout << "PASS real video/subtitle dialogue comparison, explicit scope, stale results, cancel, tampering, guards and originals\n";
}
void verifySnapshot(const QString& root)
{
    const auto source = QDir(root).filePath("snapshot.srt"); write(source, "1\n00:00:00,000 --> 00:00:01,000\nHello");
    project::MediaAssetDraft asset; QString error; std::atomic_bool cancelled{false};
    require(project::storeShotMediaAsset(root, source, "subtitle", &asset, &error), error);
    QString temporary;
    {
        media::VerifiedMediaSnapshot snapshot;
        require(snapshot.prepare(root, asset, 4 * 1024 * 1024, cancelled, &error), error); temporary = snapshot.path();
        const auto stored = QDir(root).filePath(asset.relativePath); auto bytes = read(stored); bytes[bytes.size() - 1] = 'x'; write(stored, bytes);
        require(!snapshot.verifyOriginal(cancelled, &error) && read(temporary) == read(source), "source changed after snapshot not detected");
    }
    require(!QFile::exists(temporary), "temporary media copy retained");
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir root;
    QCoreApplication::setOrganizationName("SceneForgeTests"); QCoreApplication::setApplicationName("DialogueMediaCheckTests");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, root.filePath("settings"));
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, root.filePath("settings"));
    try { verifyWorkflow(root.path()); verifySnapshot(root.path()); return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
