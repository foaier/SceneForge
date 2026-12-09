#include "../src/media/speechplan.h"
#include "../src/media/speechgenerationcontroller.h"
#include "../src/media/speechbatchcontroller.h"
#include "../src/project/projectcontroller.h"
#include "../src/project/projectpackageservice.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QSettings>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>
#include <QXmlStreamReader>
#include <iostream>
#include <source_location>
#include <stdexcept>

using namespace sceneforge;
namespace {
void require(bool ok, const QString& message, const std::source_location location = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(location.line()) + ": " + message).toStdString()); }
void waitFor(const std::function<bool()>& predicate)
{
    QElapsedTimer clock; clock.start();
    while (!predicate() && clock.elapsed() < 15000) { QEventLoop loop; QTimer::singleShot(10, &loop, &QEventLoop::quit); loop.exec(); }
    require(predicate(), "Async operation timed out");
}
void db(const QString& path, const std::function<void(QSqlDatabase&)>& action)
{
    const auto name = QUuid::createUuid().toString();
    { auto c = QSqlDatabase::addDatabase("QSQLITE", name); c.setDatabaseName(path); require(c.open(), c.lastError().text()); action(c); c.close(); }
    QSqlDatabase::removeDatabase(name);
}
void sql(QSqlDatabase& c, const QString& statement) { QSqlQuery q(c); require(q.exec(statement), q.lastError().text()); }
QString scalar(QSqlDatabase& c, const QString& statement) { QSqlQuery q(c); require(q.exec(statement) && q.next(), q.lastError().text()); return q.value(0).toString(); }
QByteArray bytes(const QString& path) { QFile f(path); require(f.open(QIODevice::ReadOnly), f.errorString()); return f.readAll(); }
QVariantMap clip(project::ProjectController& c, const QString& line, int index = 0) { return c.dialogueAudioSnapshot(line).value("candidates").toList()[index].toMap(); }
QString addLine(project::ProjectController& c, const QString& text, const QString& language = "中文")
{
    require(c.saveDialogueLine(c.newDialogueSnapshot(), {{"text", text}, {"language", language}, {"speakerKind", "narration"}, {"characterId", ""}, {"delivery", QVariantMap{}}}), c.errorMessage());
    return c.dialogueLines().last().toMap().value("id").toString();
}
void refresh(media::SpeechGenerationController& speech) { require(speech.refreshVoices(), speech.message()); waitFor([&] { return !speech.busy(); }); }
void generate(media::SpeechGenerationController& speech, const QString& line, const QString& voice)
{ require(speech.prepare(line) && speech.generate(voice, 0, true), speech.message()); waitFor([&] { return !speech.busy(); }); require(speech.previewReady(), speech.message()); }
QVariantMap retain(project::ProjectController& c, media::SpeechGenerationController& speech, const QString& line)
{
    require(speech.retain("朗读控制候选"), speech.message()); waitFor([&] { return !speech.busy(); }); require(speech.status() == "completed", speech.message());
    return c.dialogueAudioSnapshot(line).value("candidates").toList().last().toMap();
}
QByteArray pcm(const media::SpeechPreview& preview)
{
    std::atomic_bool cancelled(false); const auto result = media::readSpeechPreview(preview, cancelled);
    require(result.success, result.error); return result.pcm;
}
void validateAndRender(const QList<platform::NativeSpeechVoice>& voices)
{
    QString error; auto plan = media::defaultSpeechPlan("A&B <audio src='external'/> tomorrow", "English");
    const auto encoded = media::speechPlanXml(plan, &error); QXmlStreamReader reader(encoded); QString decoded;
    while (!reader.atEnd()) { reader.readNext(); if (reader.isStartElement()) require(reader.name() == "pitch", "User text injected XML"); if (reader.isCharacters()) decoded += reader.text(); }
    require(!reader.hasError() && decoded == plan.value("sourceText").toString(), "XML escaping changed text");
    for (const auto& value : {QVariant(true), QVariant("2"), QVariant(.5), QVariant(-11), QVariant(11)}) {
        auto invalid = plan; invalid.insert("pitch", value); require(!media::validateSpeechPlan(invalid, &error), "Invalid pitch accepted");
    }
    auto invalid = plan; invalid.insert("unexpected", true); require(!media::validateSpeechPlan(invalid, &error), "Unknown plan key accepted");
    invalid = plan; invalid.insert("sourceText", QString(QChar(1))); require(!media::validateSpeechPlan(invalid, &error), "XML control accepted");
    invalid = media::defaultSpeechPlan(QString(QChar(0xd800)), "English"); require(!media::validateSpeechPlan(invalid, &error), "Unpaired surrogate accepted");
    invalid = plan; auto segment = plan.value("segments").toList().first().toMap(); segment.insert("text", "different"); invalid.insert("segments", QVariantList{segment});
    require(!media::validateSpeechPlan(invalid, &error), "Segment changed original");
    segment = plan.value("segments").toList().first().toMap(); segment.insert("spokenText", " "); invalid.insert("segments", QVariantList{segment});
    require(!media::validateSpeechPlan(invalid, &error), "Whitespace alias removed spoken words");
    invalid = media::defaultSpeechPlan(QString(33, 'a'), "English"); QVariantList many;
    for (int i = 0; i < 33; ++i) many.append(QVariantMap{{"text", "a"}, {"spokenText", ""}, {"emphasis", false}, {"pauseAfterMs", 0}});
    invalid.insert("segments", many); require(!media::validateSpeechPlan(invalid, &error), "Unbounded segments accepted");
    invalid = media::defaultSpeechPlan(QString(7, 'a'), "English"); many.clear();
    for (int i = 0; i < 7; ++i) many.append(QVariantMap{{"text", "a"}, {"spokenText", ""}, {"emphasis", false}, {"pauseAfterMs", 5000}});
    invalid.insert("segments", many); require(!media::validateSpeechPlan(invalid, &error), "Unbounded silence accepted");
    std::atomic_bool cancelled(false);
    for (const auto& voice : voices) {
        const auto text = voice.language == "zh-CN" ? QStringLiteral("明天早上见。") : QStringLiteral("See you tomorrow morning.");
        auto controls = media::defaultSpeechPlan(text, voice.language);
        // Huihui 首次调用与后续同文普通朗读也会不同；先完成一次真实生成，
        // 再比较稳定后的同进程对照，不把引擎启动差异误判成控制参数改变。
        const auto warmup = media::generateSpeechPreview(voice, text, 0, cancelled);
        require(warmup.error.isEmpty() && !warmup.provenance.isEmpty() && !pcm(warmup).isEmpty(), warmup.error);
        const auto plain = media::generateSpeechPreview(voice, text, 0, cancelled);
        const auto neutral = media::generateSpeechPreview(voice, text, 0, cancelled, controls);
        require(plain.error.isEmpty() && neutral.error.isEmpty(), "Plain/neutral generation failed: " + plain.error + neutral.error);
        const auto plainPcm = pcm(plain), neutralPcm = pcm(neutral);
        std::cout << "NEUTRAL " << voice.language.toStdString() << " plain_bytes=" << plainPcm.size() << " neutral_bytes=" << neutralPcm.size()
            << " same=" << (plainPcm == neutralPcm) << '\n';
        require(plainPcm == neutralPcm, "Neutral plan changed actual speech");
        controls.insert("pauseBeforeMs", 600); auto segments = controls.value("segments").toList();
        auto part = segments.first().toMap(); part.insert("pauseAfterMs", 800); segments[0] = part; controls.insert("segments", segments);
        const auto paused = media::generateSpeechPreview(voice, text, 0, cancelled, controls); require(paused.error.isEmpty(), paused.error);
        const auto delta = paused.format.durationMilliseconds() - plain.format.durationMilliseconds(); const auto samples = pcm(paused);
        require(delta >= 1390 && delta <= 1410 && samples.first(600*32) == QByteArray(600*32, '\0') && samples.last(800*32) == QByteArray(800*32, '\0'), "Explicit silence not rendered");
        controls = media::defaultSpeechPlan(text, voice.language); controls.insert("pitch", 8);
        const auto high = media::generateSpeechPreview(voice, text, 0, cancelled, controls); require(high.error.isEmpty() && pcm(high) != pcm(plain), "Pitch ignored");
        controls.insert("pitch", 0); part = controls.value("segments").toList().first().toMap(); part.insert("emphasis", true); controls.insert("segments", QVariantList{part});
        const auto stressed = media::generateSpeechPreview(voice, text, 0, cancelled, controls); require(stressed.error.isEmpty() && pcm(stressed) != pcm(plain), "Emphasis ignored");
        const auto replacement = voice.language == "zh-CN" ? QStringLiteral("天亮后见。") : QStringLiteral("Meet at sunrise.");
        part.insert("emphasis", false); part.insert("spokenText", replacement); controls.insert("segments", QVariantList{part});
        const auto alias = media::generateSpeechPreview(voice, text, 0, cancelled, controls);
        const auto expected = media::generateSpeechPreview(voice, replacement, 0, cancelled);
        require(alias.error.isEmpty() && expected.error.isEmpty() && pcm(alias) == pcm(expected)
            && alias.provenance.value("speechPlan").toMap().value("sourceText") == text, "Alias failed to speak replacement or rewrote original");
        QTemporaryDir folder; const auto target = folder.filePath("cancel.wav");
        auto result = platform::synthesizeNativeSpeechPlan(voice, text, 0, controls, target, cancelled, [&] { cancelled.store(true); });
        require(result.cancelled && !result.success && !QFileInfo::exists(target), "Structured cancellation published output"); cancelled.store(false);
    }
    std::cout << "PASS bounded plan/XML data, real Chinese/English neutral/pause/pitch/emphasis/alias output and cancellation\n";
}
void workflow(const QString& root, const platform::NativeSpeechVoice& voice)
{
    project::ProjectController c; media::SpeechGenerationController speech(&c); media::SpeechBatchController batch(&c, &speech);
    require(c.setLibraryRoot(root) && c.createProject("朗读控制", {}, "series"), c.errorMessage()); refresh(speech);
    const auto line = addLine(c, "明天，车站见。"), other = addLine(c, "保持原样。"), episode = c.currentEpisodeId(), path = c.currentProjectPath();
    const auto database = QDir(path).filePath("project.sqlite");
    generate(speech, line, voice.id); const auto first = retain(c, speech, line); const auto firstId = first.value("id").toString();
    require(c.editDialogueAudio(c.dialogueAudioSnapshot(line), firstId, {{"status", "accepted"}}), c.errorMessage());
    const auto originalPath = QDir(path).filePath(first.value("asset").toMap().value("relativePath").toString());
    const auto original = bytes(originalPath);
    auto baseline = c.dialogueSpeechPlanSnapshot(line), plan = baseline.value("plan").toMap();
    plan.insert("pitch", 4); plan.insert("pauseBeforeMs", 200);
    plan.insert("segments", QVariantList{QVariantMap{{"text", "明天，"}, {"spokenText", "天亮以后，"}, {"emphasis", true}, {"pauseAfterMs", 400}},
        QVariantMap{{"text", "车站见。"}, {"spokenText", ""}, {"emphasis", false}, {"pauseAfterMs", 100}}});
    require(c.saveDialogueSpeechPlan(baseline, plan) && !c.saveDialogueSpeechPlan(baseline, {}), "Plan save or old-window rejection failed");
    require(clip(c, line).value("stale").toBool() && clip(c, line).value("status") == "accepted" && bytes(originalPath) == original, "Plan update changed adopted audio");
    generate(speech, line, voice.id); const auto second = retain(c, speech, line);
    require(second.value("generation").toMap().value("speechPlan").toMap() == plan && second.value("inputSnapshot").toMap().value("speechPlan").toMap() == plan
        && !second.value("stale").toBool() && c.dialogueAudioSnapshot(other).value("candidates").toList().isEmpty(), "Actual plan provenance/scope lost");
    require(!c.editDialogueAudio(c.dialogueAudioSnapshot(line), second.value("id").toString(), {{"generation", QVariantMap{}}}), "Generation plan is user editable");
    const auto translation = c.newDialogueSnapshot({}, {}, line).value("line").toMap(); require(!translation.contains("speechPlan"), "New translation inherited original pronunciation plan");
    require(batch.prepare("narration", {}, "中文", 0, 2) && batch.generate(voice.id, 0, true), batch.message()); waitFor([&] { return !batch.busy(); });
    require(batch.rows()[0].toMap().value("previewInfo").toMap().value("speechPlan").toMap() == plan
        && !batch.rows()[1].toMap().value("previewInfo").toMap().contains("speechPlan"), "Batch ignored or leaked per-line plan"); batch.discard(); waitFor([&] { return batch.rows().isEmpty(); });
    const auto oldPlanSnapshot = c.dialogueSpeechPlanSnapshot(line);
    require(c.saveDialogueLine(c.dialogueLineSnapshot(line), {{"text", "修改后的台词。"}, {"language", "中文"}, {"speakerKind", "narration"}, {"characterId", ""}, {"delivery", QVariantMap{}}}), c.errorMessage());
    require(c.dialogueSpeechPlanSnapshot(line).value("planStale").toBool() && !c.saveDialogueSpeechPlan(oldPlanSnapshot, plan)
        && speech.prepare(line) && !speech.generate(voice.id, 0, true) && !speech.busy(), "Stale plan silently executed/rebound");
    require(batch.prepare("narration", {}, "中文", 0, 2) && batch.generate(voice.id, 0, true), batch.message());
    waitFor([&] { return !batch.busy(); });
    require(batch.rows()[0].toMap().value("status") == "failed" && !batch.rows()[0].toMap().value("previewReady").toBool()
        && batch.rows()[1].toMap().value("previewReady").toBool(), "Stale plan did not fail independently in batch");
    batch.discard(); waitFor([&] { return batch.rows().isEmpty(); });
    require(c.saveDialogueLine(c.dialogueLineSnapshot(line), {{"text", "明天，车站见。"}, {"language", "English"}, {"speakerKind", "narration"}, {"characterId", ""}, {"delivery", QVariantMap{}}}), c.errorMessage());
    require(c.dialogueSpeechPlanSnapshot(line).value("planStale").toBool()
        && speech.prepare(line) && !speech.generate(voice.id, 0, true), "Language change reused original-language pronunciation");
    require(c.saveDialogueLine(c.dialogueLineSnapshot(line), {{"text", "明天，车站见。"}, {"language", "中文"}, {"speakerKind", "narration"}, {"characterId", ""}, {"delivery", QVariantMap{}}}), c.errorMessage());
    baseline = c.dialogueSpeechPlanSnapshot(line); const auto before = c.dialogueLines();
    db(database, [](auto& connection) { sql(connection, "CREATE TRIGGER deny_plan BEFORE INSERT ON dialogue_lines BEGIN SELECT RAISE(ABORT,'blocked'); END"); });
    require(!c.saveDialogueSpeechPlan(baseline, {}) && c.dialogueLines() == before, "Failed save mutated plan");
    db(database, [](auto& connection) { sql(connection, "DROP TRIGGER deny_plan"); });
    require(c.closeProject() && c.openProject(path) && c.dialogueSpeechPlanSnapshot(line).value("plan").toMap() == plan, c.errorMessage());
    require(c.duplicateEpisode(episode), c.errorMessage());
    const auto copiedEpisode = c.currentEpisodeId();
    c.retrySave(); waitFor([&] { return c.saveStatus() == "saved" || c.saveStatus() == "failed"; });
    require(c.saveStatus() == "saved" && c.closeProject() && c.openProject(path) && c.selectEpisode(copiedEpisode), "Copied episode could not be saved and reopened");
    require(c.dialogueLines().first().toMap().value("speechPlan").toMap() == plan, "Episode copy lost plan");
    require(c.removeEpisode(c.currentEpisodeId()) && c.selectEpisode(episode), c.errorMessage());
    c.retrySave(); waitFor([&] { return c.saveStatus() == "saved" || c.saveStatus() == "failed"; });
    require(c.saveStatus() == "saved" && c.closeProject(), "Removed episode must finish saving before close");
    project::ProjectRepository repository; project::ProjectInfo info; QString error;
    require(repository.setLibraryRoot(root, &error) && repository.openProject(path, &info, &error), error); repository.closeProject();
    for (int mode = 0; mode < 4; ++mode) {
        project::ProjectPackageContents contents; contents.storyAndScript = mode != 1; contents.media = mode != 2; contents.creativeBible = mode != 3;
        project::ProjectInfo restored; const auto package = QDir(root).filePath(QString("speech-plan-%1.sfpackage").arg(mode));
        require(project::ProjectPackageService::createPackage(info, package, contents, &error)
            && project::ProjectPackageService::restorePackage(package, root, &restored, &error) && c.openProject(restored.path), error + c.errorMessage());
        if (mode == 1) require(c.dialogueLines().isEmpty(), "Excluded story leaked plans");
        else require(c.dialogueSpeechPlanSnapshot(line).value("plan").toMap() == plan && clip(c, line, 1).value("generation").toMap().value("speechPlan").toMap() == plan
            && clip(c, line, 1).value("fileMissing").toBool() == (mode == 2), "Plan package roundtrip failed");
        require(c.closeProject(), c.errorMessage());
    }
    require(c.openProject(path) && c.saveDialogueSpeechPlan(c.dialogueSpeechPlanSnapshot(line), {})
        && !c.dialogueLineSnapshot(line).value("line").toMap().contains("speechPlan") && clip(c, line, 1).value("stale").toBool(), "Clear lost old generation or retained control");
    require(c.closeProject(), c.errorMessage());
    db(database, [](auto& connection) {
        sql(connection, "UPDATE dialogue_lines SET data_json=json_set(data_json,'$.audioCandidates[1].generation.speechPlan.pitch',-3) WHERE json_array_length(json_extract(data_json,'$.audioCandidates'))=2");
    });
    require(!c.openProject(path), "Mismatched generation plan and original snapshot accepted");
    std::cout << "PASS plan confirmation, individual/batch generation, original/other-line isolation, stale rejection, atomic failure, provenance/reopen/copy/package/clear\n";
}
void migration(const QString& root, const platform::NativeSpeechVoice& voice)
{
    project::ProjectController c; media::SpeechGenerationController speech(&c);
    require(c.setLibraryRoot(root) && c.createProject("Legacy plan", {}, "series"), c.errorMessage()); const auto line = addLine(c, "保留旧数据。");
    require(c.createBibleItem("character", "旧角色", {}), c.errorMessage());
    const auto actor = c.bibleItems().first().toMap().value("id").toString();
    require(c.saveDialogueLine(c.dialogueLineSnapshot(line), {{"text", "保留旧数据。"}, {"language", "中文"}, {"speakerKind", "character"}, {"characterId", actor}, {"delivery", QVariantMap{}}}), c.errorMessage());
    const auto path = c.currentProjectPath(), database = QDir(path).filePath("project.sqlite"); refresh(speech); generate(speech, line, voice.id);
    const auto first = retain(c, speech, line);
    require(c.saveDialogueVoiceSelection(c.dialogueVoiceSelectionSnapshot(line, first.value("id").toString(), false)), c.errorMessage());
    generate(speech, line, voice.id); retain(c, speech, line);
    require(c.closeProject(), c.errorMessage()); QString original, profile;
    db(database, [&](auto& connection) { original = scalar(connection, "SELECT data_json FROM dialogue_lines"); profile = scalar(connection, "SELECT settings_json FROM voice_profiles"); sql(connection, "DROP TABLE IF EXISTS edit_sequence_history"); sql(connection, "DROP TABLE IF EXISTS edit_sequence_versions"); sql(connection, "DROP TABLE IF EXISTS subtitle_tracks"); sql(connection, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(connection, "PRAGMA user_version=32"); });
    require(c.openProject(path) && c.closeProject(), c.errorMessage());
    db(database, [&](auto& connection) { require(scalar(connection, "PRAGMA user_version") == "64" && scalar(connection, "SELECT data_json FROM dialogue_lines") == original
        && scalar(connection, "SELECT settings_json FROM voice_profiles") == profile, "Migration rewrote old JSON or saved role selection"); });
    require(!QDir(QDir(path).filePath("backups/migrations")).entryList({"before-schema-33-*.sqlite"}, QDir::Files).isEmpty(), "Migration backup missing");
    db(database, [](auto& connection) { sql(connection, "DROP TABLE IF EXISTS edit_sequence_history"); sql(connection, "DROP TABLE IF EXISTS edit_sequence_versions"); sql(connection, "DROP TABLE IF EXISTS subtitle_tracks"); sql(connection, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(connection, "PRAGMA user_version=32"); sql(connection, "UPDATE dialogue_lines SET data_json=json_set(data_json,'$.speechPlan',json('{}'))"); });
    auto originalBytes = bytes(database); require(!c.openProject(path) && bytes(database) == originalBytes, "Empty plan accepted or original changed");
    db(database, [&](auto& connection) { QSqlQuery q(connection); q.prepare("UPDATE dialogue_lines SET data_json=?"); q.addBindValue(original); require(q.exec(), q.lastError().text()); });
    require(c.openProject(path), c.errorMessage()); auto plan = c.dialogueSpeechPlanSnapshot(line).value("plan").toMap();
    require(c.saveDialogueSpeechPlan(c.dialogueSpeechPlanSnapshot(line), plan) && c.closeProject(), c.errorMessage());
    db(database, [](auto& connection) { sql(connection, "DROP TABLE IF EXISTS edit_sequence_history"); sql(connection, "DROP TABLE IF EXISTS edit_sequence_versions"); sql(connection, "DROP TABLE IF EXISTS subtitle_tracks"); sql(connection, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(connection, "PRAGMA user_version=32"); });
    originalBytes = bytes(database); require(!c.openProject(path) && bytes(database) == originalBytes, "Future plan accepted by old migration");
    std::cout << "PASS v32-to-v33 backup/unchanged old generation JSON, empty and future plan rejection with original preservation\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir root;
    QCoreApplication::setOrganizationName("SceneForgeTests"); QCoreApplication::setApplicationName("SpeechPlanTests");
    QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, root.filePath("settings"));
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, root.filePath("system-settings"));
    std::atomic_bool stop(false); const auto voices = platform::installedNativeSpeechVoices(stop);
    if (voices.voices.isEmpty()) return 77;
    auto voice = voices.voices.first(); for (const auto& v : voices.voices) if (v.language == "zh-CN") voice = v;
    try { validateAndRender(voices.voices); workflow(root.path(), voice); migration(root.path(), voice); return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
