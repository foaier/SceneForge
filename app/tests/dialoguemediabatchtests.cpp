#include "../src/media/dialoguemediabatchcontroller.h"
#include "../src/media/dialoguemediacheckcontroller.h"
#include "../src/media/dialogueaudiocontroller.h"
#include "../src/project/projectcontroller.h"
#include "videofixture.h"
#include "wavefixture.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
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
QByteArray read(const QString& path) { QFile file(path); require(file.open(QIODevice::ReadOnly), file.errorString()); return file.readAll(); }
void write(const QString& path, const QByteArray& bytes) { QFile file(path); require(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(), "write fixture"); }
QVariantMap rowFor(const QVariantList& rows, const QString& line) {
    for (const auto& row : rows) if (row.toMap().value("lineId") == line) return row.toMap();
    throw std::runtime_error("missing row");
}
bool hasRule(const QVariantMap& row, const QString& rule) {
    for (const auto& finding : row.value("findings").toList()) if (finding.toMap().value("rule") == rule) return true;
    return false;
}
struct Fixture {
    project::ProjectController c;
    media::DialogueAudioController audio{&c};
    media::DialogueMediaCheckController single{&c};
    media::DialogueMediaBatchController batch{&c};
    QString root, wave, shot, video, subtitle, storedSubtitle;
    QByteArray subtitleBytes;
    explicit Fixture(const QString& directory) : root(directory) {
        QDir().mkpath(root); QString error;
        wave = QDir(root).filePath("voice.wav");
        const auto movie = QDir(root).filePath("picture.mp4"), sub = QDir(root).filePath("words.srt");
        subtitleBytes = QStringLiteral("1\n00:00:00,000 --> 00:00:00,800\n天亮后见。\n\n2\n00:00:00,200 --> 00:00:00,700\n字幕不同。\n").toUtf8();
        write(sub, subtitleBytes); require(writeVideoFixture(movie, &error) && writeSilentWave(wave), error);
        require(c.setLibraryRoot(QDir(root).filePath("library")) && c.createProject("Batch media", {}, "series") && c.createScene(), c.errorMessage());
        require(c.createShot(id(c.scenes())), c.errorMessage()); shot = id(c.shots());
        require(c.importShotMediaAsset(shot, "video", QUrl::fromLocalFile(movie), "video_reference")
            && c.importShotMediaAsset(shot, "subtitle", QUrl::fromLocalFile(sub), "subtitle_reference"), c.errorMessage());
        for (const auto& item : c.mediaAssets()) {
            const auto asset = item.toMap();
            if (asset.value("mediaType") == "video") video = asset.value("id").toString();
            if (asset.value("mediaType") == "subtitle") { subtitle = asset.value("id").toString(); storedSubtitle = QDir(c.currentProjectPath()).filePath(asset.value("relativePath").toString()); }
        }
    }
    QString addLine(const QString& language = "中文", int cue = 1, double placement = 0, bool recorded = true, bool linked = true) {
        require(c.saveDialogueLine(c.newDialogueSnapshot(), {{"text", "天亮后见。"}, {"language", language},
            {"speakerKind", "narration"}, {"characterId", ""}, {"delivery", QVariantMap{}}}), c.errorMessage());
        const auto line = c.dialogueLines().last().toMap().value("id").toString();
        if (!recorded) return line;
        require(audio.importRecording(line, QUrl::fromLocalFile(wave), "Original recording", "Self-created silence", "unknown", {}), audio.message());
        waitFor([&] { return !audio.busy(); }); require(audio.status() == "completed", audio.message());
        const auto candidate = candidateId(line);
        require(c.editDialogueAudio(c.dialogueAudioSnapshot(line), candidate, {{"shotId", shot}, {"placementSeconds", placement}, {"status", "accepted"}}), c.errorMessage());
        if (linked) {
            require(single.start(line, candidate, video, cue ? subtitle : QString{}, cue != 0), single.message()); waitFor([&] { return !single.busy(); });
            require(!single.report().isEmpty(), single.message());
            if (cue) require(single.compareSubtitle(cue, true), "subtitle selection");
            require(single.saveSelection(true), single.message()); waitFor([&] { return !single.busy(); });
            require(c.dialogueMediaLinkStatus(line, candidate).value("status") == "linked", single.message());
        }
        return line;
    }
    QString candidateId(const QString& line) const { return id(c.dialogueAudioSnapshot(line).value("candidates").toList()); }
    void run(const QString& language = "中文") {
        require(batch.prepare(language) && batch.start(true), batch.message()); waitFor([&] { return !batch.busy(); });
    }
};
void workflow(const QString& root)
{
    Fixture f(root);
    const auto good = f.addLine(), outside = f.addLine("中文", 2, .6), noSubtitle = f.addLine("中文", 0);
    const auto missing = f.addLine("中文", 0, 0, false), unlinked = f.addLine("中文", 0, 0, true, false), stale = f.addLine();
    require(f.c.editDialogueAudio(f.c.dialogueAudioSnapshot(stale), f.candidateId(stale), {{"placementSeconds", .1}}), f.c.errorMessage());
    const auto english = f.addLine("English", 0, 0, false);
    require(f.c.saveDialogueLine(f.c.dialogueLineSnapshot(noSubtitle), {{"text", "天亮后见。"}, {"language", "中文"},
        {"speakerKind", "narration"}, {"characterId", ""}, {"delivery", QVariantMap{{"emotion", "紧张"}}}}), f.c.errorMessage());
    const auto before = f.c.dialogueLines();
    require(!f.batch.start(true) && f.batch.prepare("中文") && !f.batch.start(false), "implicit batch start");
    require(f.batch.summary().value("lineCount").toInt() == 6 && f.batch.summary().value("readyCount").toInt() == 3, "language/ready scope wrong");
    require(rowFor(f.batch.rows(), missing).value("state") == "missing_audio"
        && rowFor(f.batch.rows(), unlinked).value("state") == "unlinked" && rowFor(f.batch.rows(), stale).value("state") == "needs_review", "missing/stale rows omitted");
    require(f.batch.start(true), f.batch.message());
    require(f.c.audioIoBusy() && !f.c.closeProject() && !f.c.beginAudioIo() && !f.single.recheckSaved(good, f.candidateId(good)), "batch IO not exclusive");
    waitFor([&] { return !f.batch.busy(); });
    const auto result = f.batch.summary();
    require(result.value("checkedCount").toInt() == 3 && result.value("unavailableCount").toInt() == 3
        && result.value("finalVerificationComplete").toBool() && !f.c.audioIoBusy(), f.batch.message());
    const auto goodRow = rowFor(f.batch.rows(), good), badRow = rowFor(f.batch.rows(), outside);
    require(goodRow.value("sourcesVerified").toBool() && goodRow.value("report").toMap().value("frameCount").toInt() == 25
        && !goodRow.value("report").toMap().contains("cues") && goodRow.value("comparison").toMap().value("cue").toMap().value("index").toInt() == 1, "actual timing/explicit cue missing");
    require(hasRule(badRow, "outside_video") && hasRule(badRow, "subtitle_text") && hasRule(badRow, "subtitle_coverage")
        && hasRule(rowFor(f.batch.rows(), noSubtitle), "subtitle_unlinked") && hasRule(rowFor(f.batch.rows(), noSubtitle), "stale_audio"), "independent findings missing");
    require(f.c.dialogueLines() == before && read(f.storedSubtitle) == f.subtitleBytes, "read-only check changed relations/originals");
    require(f.batch.prepare("english") && f.batch.rows().size() == 1 && rowFor(f.batch.rows(), english).value("state") == "missing_audio"
        && !f.batch.start(true), "English scope borrowed Chinese audio");
    std::cout << "PASS multilingual checklist, actual timing and cue findings, unavailable rows, IO exclusion and read-only identity\n";
}
void failuresAndCancellation(const QString& root)
{
    Fixture f(root); const auto first = f.addLine(), second = f.addLine("中文", 0);
    require(f.batch.prepare("中文"), f.batch.message());
    auto changed = f.subtitleBytes; changed[changed.size() - 2] ^= 1; write(f.storedSubtitle, changed);
    require(f.batch.start(true), f.batch.message()); waitFor([&] { return !f.batch.busy(); });
    require(rowFor(f.batch.rows(), first).value("state") == "failed" && rowFor(f.batch.rows(), second).value("state") == "checked", "one failed source swallowed other rows");
    write(f.storedSubtitle, f.subtitleBytes);
    require(f.batch.prepare("中文"), f.batch.message());
    require(QFile::remove(f.storedSubtitle), "remove test fixture");
    require(f.batch.start(true), f.batch.message()); waitFor([&] { return !f.batch.busy(); });
    require(rowFor(f.batch.rows(), first).value("state") == "failed" && rowFor(f.batch.rows(), second).value("sourcesVerified").toBool(), "missing source wiped unaffected results");
    write(f.storedSubtitle, f.subtitleBytes);
    require(f.batch.prepare("中文") && f.batch.start(true), f.batch.message()); f.batch.cancel(); waitFor([&] { return !f.batch.busy(); });
    require(f.batch.summary().value("cancelled").toBool() && !f.batch.summary().value("finalVerificationComplete").toBool()
        && f.batch.rows().size() == 2 && !f.c.audioIoBusy(), "cancel lost checklist or claimed final verification");
    require(f.batch.prepare("中文"), f.batch.message());
    require(f.c.editDialogueAudio(f.c.dialogueAudioSnapshot(first), f.candidateId(first), {{"placementSeconds", .1}}), f.c.errorMessage());
    require(!f.batch.prepared() && f.batch.rows().isEmpty() && !f.batch.start(true), "stale plan was allowed to start");
    const auto episode = f.c.currentEpisodeId(); require(f.c.createEpisode("Other episode"), f.c.errorMessage()); const auto other = f.c.currentEpisodeId();
    require(f.c.selectEpisode(episode) && f.batch.prepare("中文") && f.batch.start(true), f.batch.message());
    require(f.c.selectEpisode(other), f.c.errorMessage()); waitFor([&] { return !f.batch.busy(); });
    require(f.batch.rows().isEmpty() && !f.batch.summary().value("finished").toBool() && !f.c.audioIoBusy(), "late results crossed episode");
    require(f.c.selectEpisode(episode), f.c.errorMessage());
    { media::DialogueMediaBatchController temporary(&f.c); require(temporary.prepare("中文") && temporary.start(true), temporary.message()); }
    require(!f.c.audioIoBusy(), "destruction did not release IO");
    std::cout << "PASS per-item tampering/missing failures, cancellation, stale plan, episode switch and destructor\n";
}
void formalSubtitles(const QString& root)
{
    Fixture f(root);
    const auto first = f.addLine("中文", 0, 0, true, false), second = f.addLine("中文", 0, .4, true, false);
    const auto missingSubtitle = f.addLine("中文", 0, 0, true, false), missingAudio = f.addLine("中文", 0, 0, false, false);
    const auto episodeZero = f.addLine("中文", 0, 0, true, false), english = f.addLine("English", 0, 0, true, false);
    require(f.c.editDialogueAudio(f.c.dialogueAudioSnapshot(episodeZero), f.candidateId(episodeZero), {{"shotId", ""}}), f.c.errorMessage());
    for (const auto& line : {first, second, episodeZero, english}) require(f.c.createSubtitleFromDialogue(f.c.dialogueAudioSnapshot(line)), f.c.errorMessage());
    const auto snapshot = [&] { return f.c.subtitleTrackSnapshot(id(f.c.subtitleTracks())); };
    const auto firstCue = snapshot().value("track").toMap().value("segments").toList().first().toMap();
    const auto trackId = snapshot().value("track").toMap().value("id").toString(), firstId = firstCue.value("id").toString();
    require(f.c.saveSubtitleSegment(snapshot(), firstId, {{"text", "字幕修改"}, {"startMilliseconds", 100}, {"endMilliseconds", 1100}}), f.c.errorMessage());
    const auto before = f.c.subtitleTracks(), beforeLines = f.c.dialogueLines();
    require(f.batch.prepareSubtitles("中文"), f.batch.message());
    require(f.batch.summary().value("itemCount").toInt() == 5 && f.batch.summary().value("readyCount").toInt() == 0
        && !f.batch.start(true), "unselected formal videos were read");
    require(rowFor(f.batch.rows(), first).value("state") == "missing_video"
        && rowFor(f.batch.rows(), missingSubtitle).value("state") == "missing_subtitle"
        && rowFor(f.batch.rows(), missingAudio).value("state") == "missing_audio"
        && rowFor(f.batch.rows(), episodeZero).value("message").toString().contains("本集零点"), "unavailable formal rows lost");
    require(!f.batch.selectSubtitleVideo(firstId, "unknown-video") && !f.batch.selectSubtitleVideo("unknown-row", f.video), "foreign formal selection accepted");
    require(f.batch.selectSubtitleVideo(firstId, f.video), f.batch.message());
    require(f.batch.summary().value("readyCount").toInt() == 2 && rowFor(f.batch.rows(), second).value("selectedVideoId") == f.video, "same-shot scope not explicit/shared");
    require(f.batch.selectSubtitleVideo(firstId, {}) && f.batch.summary().value("readyCount").toInt() == 0, "clearing shot choice retained readiness");
    require(f.batch.selectSubtitleVideo(firstId, f.video) && !f.batch.start(false) && f.batch.start(true), f.batch.message());
    waitFor([&] { return !f.batch.busy(); });
    require(f.batch.summary().value("checkedCount").toInt() == 2 && f.batch.summary().value("unavailableCount").toInt() == 3
        && f.batch.summary().value("finalVerificationComplete").toBool(), f.batch.message());
    const auto row = rowFor(f.batch.rows(), first), result = row.value("report").toMap();
    require(row.value("sourcesVerified").toBool() && result.value("frameCount").toInt() == 25
        && result.value("formalSubtitle").toMap().value("trackId") == trackId
        && row.value("comparison").toMap().value("cue").toMap().value("id") == firstId
        && row.value("comparison").toMap().value("startOffsetMilliseconds").toDouble() == 100, "formal timing identity missing");
    require(hasRule(row, "subtitle_text") && hasRule(row, "subtitle_overlap") && hasRule(row, "subtitle_outside_video")
        && hasRule(row, "subtitle_review") && !hasRule(row, "subtitle_unlinked"), "formal findings wrong");
    require(f.c.subtitleTracks() == before && f.c.dialogueLines() == beforeLines && read(f.storedSubtitle) == f.subtitleBytes, "batch changed confirmed data");
    require(f.batch.prepareSubtitles("english") && f.batch.rows().size() == 1
        && f.batch.summary().value("readyCount").toInt() == 0 && rowFor(f.batch.rows(), english).value("state") == "missing_video", "language borrowed video selection or rows");
    const auto englishId = f.batch.rows().first().toMap().value("rowId").toString();
    require(f.batch.selectSubtitleVideo(englishId, f.video) && f.batch.start(true), f.batch.message()); waitFor([&] { return !f.batch.busy(); });
    require(f.batch.summary().value("checkedCount").toInt() == 1 && !hasRule(f.batch.rows().first().toMap(), "subtitle_overlap"), "another language or self counted as peer");
    require(f.batch.prepareSubtitles("中文") && f.batch.selectSubtitleVideo(firstId, f.video), f.batch.message());
    require(f.c.saveSubtitleSegment(snapshot(), firstId, {{"text", "第三次修订"}, {"startMilliseconds", 0}, {"endMilliseconds", 800}}), f.c.errorMessage());
    require(!f.batch.prepared() && f.batch.rows().isEmpty() && !f.batch.start(true), "old formal revision remained runnable");
    require(f.batch.prepareSubtitles("中文") && f.batch.selectSubtitleVideo(firstId, f.video), f.batch.message());
    require(f.c.editDialogueAudio(f.c.dialogueAudioSnapshot(first), f.candidateId(first), {{"status", "rejected"}}), f.c.errorMessage());
    require(!f.batch.prepared() && f.batch.rows().isEmpty(), "changed adoption retained plan");
    const auto rejectedPlan = media::planFormalSubtitleBatch(f.c, "中文", {{f.shot, f.video}});
    require(rejectedPlan.entries.first().row.value("state") == "input_error", "old adopted candidate still readable");
    require(f.c.editDialogueAudio(f.c.dialogueAudioSnapshot(first), f.candidateId(first), {{"status", "accepted"}}), f.c.errorMessage());
    const auto path = f.c.currentProjectPath(); require(f.c.closeProject() && f.c.openProject(path), f.c.errorMessage());
    require(f.batch.prepareSubtitles("中文") && f.batch.selectSubtitleVideo(firstId, f.video) && f.batch.start(true), f.batch.message());
    f.batch.cancel(); waitFor([&] { return !f.batch.busy(); });
    require(f.batch.summary().value("cancelled").toBool() && !f.batch.summary().value("finalVerificationComplete").toBool()
        && f.batch.rows().size() == 5 && !f.c.audioIoBusy(), "formal cancellation lost unavailable rows");
    const auto oldEpisode = f.c.currentEpisodeId(); require(f.c.createEpisode("Other"), f.c.errorMessage()); const auto newEpisode = f.c.currentEpisodeId();
    require(f.c.selectEpisode(oldEpisode) && f.batch.prepareSubtitles("中文") && f.batch.selectSubtitleVideo(firstId, f.video) && f.batch.start(true), f.batch.message());
    require(f.c.selectEpisode(newEpisode), f.c.errorMessage()); waitFor([&] { return !f.batch.busy(); });
    require(f.batch.rows().isEmpty() && !f.c.audioIoBusy(), "formal result crossed episodes");
    std::cout << "PASS formal batch language/shot selection, identities/findings, unavailable rows, read-only checks, invalidation, reopen and cancellation\n";
}
void formalSourceChanges(const QString& root)
{
    Fixture f(root); const auto first = f.addLine("中文", 0, 0, true, false), second = f.addLine("中文", 0, 0, true, false);
    for (const auto& line : {first, second}) require(f.c.createSubtitleFromDialogue(f.c.dialogueAudioSnapshot(line)), f.c.errorMessage());
    const auto entries = media::planFormalSubtitleBatch(f.c, "中文", {{f.shot, f.video}}).entries;
    const auto firstId = entries.first().row.value("rowId").toString();
    const auto asset = f.c.dialogueAudioSnapshot(first).value("candidates").toList().first().toMap().value("asset").toMap();
    const auto audioPath = QDir(f.c.currentProjectPath()).filePath(asset.value("relativePath").toString());
    const auto original = read(audioPath); auto changed = original; changed[changed.size() - 1] ^= 1;
    std::atomic_bool cancelled{false}; bool modified = false;
    const auto checked = media::checkDialogueMediaBatch(entries, cancelled, [&](int index, const QVariantMap& row) {
        if (index == 0 && row.value("state") == "checked" && !modified) { write(audioPath, changed); modified = true; }
    });
    require(modified && checked.finalVerificationComplete && rowFor(checked.rows, first).value("state") == "source_changed"
        && !rowFor(checked.rows, first).contains("comparison") && rowFor(checked.rows, second).value("sourcesVerified").toBool(), "formal end check retained changed source");
    write(audioPath, original);
    require(f.batch.prepareSubtitles("中文") && f.batch.selectSubtitleVideo(firstId, f.video), f.batch.message());
    require(QFile::remove(audioPath), "remove original fixture");
    require(f.batch.start(true), f.batch.message()); waitFor([&] { return !f.batch.busy(); });
    require(rowFor(f.batch.rows(), first).value("state") == "failed" && rowFor(f.batch.rows(), second).value("sourcesVerified").toBool(), "missing audio invalidated whole formal batch");
    write(audioPath, original);
    const auto partial = media::checkDialogueMediaBatch(entries, cancelled, [&](int index, const QVariantMap& row) {
        if (index == 0 && row.value("state") == "checked") cancelled.store(true);
    });
    require(rowFor(partial.rows, first).value("state") == "checked" && rowFor(partial.rows, second).value("state") == "not_checked"
        && !partial.finalVerificationComplete && !rowFor(partial.rows, first).value("sourcesVerified").toBool(), "formal cancellation reported complete source verification");
    require(f.c.removeDialogueLine(f.c.dialogueLineSnapshot(first)), f.c.errorMessage());
    require(f.batch.prepareSubtitles("中文") && rowFor(f.batch.rows(), first).value("state") == "input_error"
        && !rowFor(f.batch.rows(), first).value("lineAvailable").toBool(), "orphan formal subtitle disappeared");
    std::cout << "PASS formal source disappearance/tampering, partial cancellation and orphan subtitle inventory\n";
}
void endVerification(const QString& root)
{
    Fixture f(root); const auto first = f.addLine(), second = f.addLine("中文", 0);
    const auto entries = media::planDialogueMediaBatch(f.c, "中文").entries;
    std::atomic_bool cancelled{false}; bool changed = false;
    const auto result = media::checkDialogueMediaBatch(entries, cancelled, [&](int index, const QVariantMap& row) {
        if (index == 0 && row.value("state") == "checked" && !changed) {
            auto bytes = f.subtitleBytes; bytes[bytes.size() - 2] ^= 1; write(f.storedSubtitle, bytes); changed = true;
        }
    });
    require(changed && result.finalVerificationComplete && rowFor(result.rows, first).value("state") == "source_changed"
        && !rowFor(result.rows, first).contains("report") && rowFor(result.rows, second).value("sourcesVerified").toBool(), "end verification accepted previously changed source");
    write(f.storedSubtitle, f.subtitleBytes);
    const auto partial = media::checkDialogueMediaBatch(entries, cancelled, [&](int index, const QVariantMap& row) {
        if (index == 0 && row.value("state") == "checked") cancelled.store(true);
    });
    require(rowFor(partial.rows, first).value("state") == "checked" && rowFor(partial.rows, second).value("state") == "not_checked"
        && !partial.finalVerificationComplete && !rowFor(partial.rows, first).value("sourcesVerified").toBool(), "cancelled batch lost historical results or marked remaining checked");
    cancelled.store(false);
    auto wrongCue = entries; wrongCue[0].cue.insert("text", "a different confirmed caption");
    const auto mismatch = media::checkDialogueMediaBatch(wrongCue, cancelled, [](int, const QVariantMap&) {});
    require(rowFor(mismatch.rows, first).value("state") == "failed" && rowFor(mismatch.rows, second).value("state") == "checked", "same cue number accepted wrong saved caption");
    cancelled.store(true);
    const auto preCancelled = media::checkDialogueMediaBatch(entries, cancelled, [](int, const QVariantMap&) {});
    require(rowFor(preCancelled.rows, first).value("state") == "not_checked" && rowFor(preCancelled.rows, second).value("state") == "not_checked", "pre-cancel performed media work");
    std::cout << "PASS end-of-batch full digest, independent affected rows, cancellation boundary and complete cue identity\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir directory;
    QCoreApplication::setOrganizationName("SceneForgeBatchTests"); QCoreApplication::setApplicationName("BatchTests");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.filePath("settings"));
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, directory.filePath("system"));
    try {
        require(directory.isValid(), "temporary directory"); workflow(directory.filePath("workflow"));
        failuresAndCancellation(directory.filePath("failures")); endVerification(directory.filePath("verification"));
        formalSubtitles(directory.filePath("formal")); formalSourceChanges(directory.filePath("formal-sources"));
    }
    catch (const std::exception& error) { std::cerr << "FAIL " << error.what() << '\n'; return 1; }
    return 0;
}
