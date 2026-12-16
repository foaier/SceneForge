#include "../src/project/projectcontroller.h"
#include "../src/project/dialogueline.h"
#include "../src/project/projectpackageservice.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QJsonDocument>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>
#include <functional>
#include <iostream>
#include <stdexcept>

using namespace sceneforge::project;
namespace {
void require(bool condition, const QString& message) { if (!condition) throw std::runtime_error(message.toStdString()); }
QString id(const QVariantList& list, qsizetype index = 0) { return list[index].toMap().value("id").toString(); }
void save(ProjectController& c)
{
    c.retrySave();
    QEventLoop loop;
    QObject::connect(&c, &ProjectController::saveStatusChanged, &loop, [&] {
        if (c.saveStatus() != "saving" && c.saveStatus() != "pending") loop.quit();
    });
    QTimer::singleShot(5000, &loop, &QEventLoop::quit);
    if (c.saveStatus() != "saved") loop.exec();
    require(c.saveStatus() == "saved", c.errorMessage());
}
QVariantMap values(const QString& text, const QString& language = QStringLiteral("中文"), const QString& character = {})
{
    return {{"text", text}, {"language", language}, {"speakerKind", character.isEmpty() ? "narration" : "character"},
        {"characterId", character}, {"delivery", QVariantMap{{"tone", QStringLiteral("克制")}, {"emotion", QStringLiteral("期待")},
        {"pauses", QStringLiteral("句中停顿")}, {"emphasis", QStringLiteral("天亮")}, {"pronunciation", QStringLiteral("重读末词")}, {"pace", QStringLiteral("偏慢")}}}};
}
void db(const QString& path, const std::function<void(QSqlDatabase&)>& action)
{
    const auto name = QUuid::createUuid().toString();
    { auto database = QSqlDatabase::addDatabase("QSQLITE", name); database.setDatabaseName(path);
      require(database.open(), database.lastError().text()); action(database); database.close(); }
    QSqlDatabase::removeDatabase(name);
}
void sql(QSqlDatabase& database, const QString& statement)
{
    QSqlQuery query(database); require(query.exec(statement), query.lastError().text());
}
QByteArray bytes(const QString& path) { QFile file(path); require(file.open(QIODevice::ReadOnly), file.errorString()); return file.readAll(); }
QVariantMap view(ProjectController& c, const QString& line) { return c.dialogueLineSnapshot(line).value("line").toMap(); }

void verifyEditingAndSources()
{
    QTemporaryDir root;
    ProjectController c;
    require(c.setLibraryRoot(root.path()) && c.createProject("Dialogue", {}, "series")
        && c.createBibleItem("character", QStringLiteral("林岚"), {}), c.errorMessage());
    const auto character = id(c.bibleItems()), block = id(c.scriptBlocks()), episode = c.currentEpisodeId(), path = c.currentProjectPath();
    const auto database = QDir(path).filePath("project.sqlite");
    require(c.updateScriptBlock(block, "dialogue", QStringLiteral("等到天亮。")), c.errorMessage());
    auto baseline = c.newDialogueSnapshot(block);
    auto invalid = values("", "中文", character);
    require(!c.saveDialogueLine(baseline, invalid) && c.dialogueLines().isEmpty(), "Empty dialogue accepted");
    invalid = values("hello", "中文", character); invalid["delivery"] = QVariantMap{{"tone", 2}};
    require(!c.saveDialogueLine(baseline, invalid), "Non-text delivery accepted");
    invalid = values("hello", "中文", QUuid::createUuid().toString(QUuid::WithoutBraces));
    require(!c.saveDialogueLine(baseline, invalid), "Unknown character accepted");
    require(c.saveDialogueLine(baseline, values(QStringLiteral("我会等到天亮。"), "中文", character)), c.errorMessage());
    const auto original = id(c.dialogueLines());
    require(c.scriptBlocks()[0].toMap().value("text") == QStringLiteral("等到天亮。"), "Dialogue replaced script");
    require(view(c, original).value("sourceStatus") == "current", "Source missing");
    require(c.saveDialogueLine(c.newDialogueSnapshot({}, {}, original), values("I'll wait until dawn.", "English", character)), c.errorMessage());
    const auto translation = id(c.dialogueLines(), 1);
    require(!c.removeDialogueLine(c.dialogueLineSnapshot(original)), "Original removed with live translation");
    require(c.updateScriptBlock(block, "dialogue", QStringLiteral("黎明前回来。")), c.errorMessage());
    require(view(c, original).value("sourceStatus") == "changed" && view(c, original).value("text") == QStringLiteral("我会等到天亮。"), "Script change overwrote dialogue");
    baseline = c.dialogueLineSnapshot(original);
    require(c.saveDialogueLine(baseline, values(QStringLiteral("我在黎明前回来。"), "中文", character), true), c.errorMessage());
    require(!c.saveDialogueLine(baseline, values("stale")), "Stale editor accepted");
    require(view(c, translation).value("translationStale").toBool()
        && view(c, translation).value("text") == "I'll wait until dawn.", "Translation lost or not stale");
    require(c.saveDialogueLine(c.dialogueLineSnapshot(translation), values("I'll return before dawn.", "English", character), true), c.errorMessage());
    require(!view(c, translation).value("translationStale").toBool(), "Translation review not saved");
    baseline = c.dialogueLineSnapshot(original);
    require(c.saveVoiceProfile(c.voiceProfileSnapshot(character, "中文", false), {{"traits", "warm"}}), c.errorMessage());
    require(!c.saveDialogueLine(baseline, values("stale voice")), "Voice change not included in baseline");
    const auto before = c.dialogueLines();
    db(database, [](auto& database) { sql(database, "CREATE TRIGGER reject_dialogue BEFORE INSERT ON dialogue_lines BEGIN SELECT RAISE(ABORT,'controlled failure'); END"); });
    require(!c.saveDialogueLine(c.dialogueLineSnapshot(original), values("failed")) && c.dialogueLines() == before, "Failed save changed memory");
    db(database, [](auto& database) { sql(database, "DROP TRIGGER reject_dialogue"); });
    require(c.closeProject() && c.openProject(path) && c.dialogueLines() == before, c.errorMessage());
    baseline = c.dialogueLineSnapshot(original);
    require(c.createEpisode("Second") && !c.saveDialogueLine(baseline, values("wrong episode")) && c.selectEpisode(episode), "Stale episode accepted");
    require(c.removeScriptBlock(block) && c.removeBibleItem(character), c.errorMessage());
    require(view(c, original).value("sourceStatus") == "missing" && view(c, original).value("characterMissing").toBool(), "Deleted source or character silently rebound");
    require(c.saveDialogueLine(c.dialogueLineSnapshot(original), values("Manual revision", "中文", character)), c.errorMessage());
    require(!c.saveDialogueLine(c.dialogueLineSnapshot(original), values("Manual revision", "中文", character), true), "Missing source acknowledged");
    require(c.removeDialogueLine(c.dialogueLineSnapshot(translation)) && c.removeDialogueLine(c.dialogueLineSnapshot(original)), c.errorMessage());
    save(c);
    require(c.closeProject() && c.openProject(path) && c.dialogueLines().isEmpty(), c.errorMessage());
}

void verifyTranslationCandidateDecisions()
{
    QTemporaryDir root;
    ProjectController c;
    require(c.setLibraryRoot(root.path()) && c.createProject("Translation candidates", {}, "series"), c.errorMessage());
    require(c.updateScriptBlock(id(c.scriptBlocks()), "dialogue", "Original line"), c.errorMessage());
    require(c.saveDialogueLine(c.newDialogueSnapshot(), values("原始台词", "中文")), c.errorMessage());
    const auto originalId = id(c.dialogueLines());
    const auto firstDraft = c.newDialogueSnapshot({}, {}, originalId);
    require(firstDraft.value("line").toMap().value("translationStatus") == "candidate",
        "New translation did not start as a candidate");
    require(c.saveDialogueLine(firstDraft, values("First translation", "English")), c.errorMessage());
    const auto firstId = id(c.dialogueLines(), 1);
    require(c.setDialogueTranslationStatus(c.dialogueLineSnapshot(firstId), "accepted"), c.errorMessage());
    require(view(c, firstId).value("translationStatus") == "accepted", "Translation was not accepted");

    require(c.saveDialogueLine(c.newDialogueSnapshot({}, {}, originalId), values("Alternative translation", "English")), c.errorMessage());
    const auto secondId = id(c.dialogueLines(), 2);
    require(c.setDialogueTranslationStatus(c.dialogueLineSnapshot(secondId), "accepted"), c.errorMessage());
    require(view(c, firstId).value("translationStatus") == "candidate"
        && view(c, secondId).value("translationStatus") == "accepted",
        "Accepting an alternative did not return the previous accepted candidate to review");
    require(c.setDialogueTranslationStatus(c.dialogueLineSnapshot(secondId), "rejected"), c.errorMessage());
    require(view(c, secondId).value("translationStatus") == "rejected"
        && view(c, secondId).value("text") == "Alternative translation", "Rejecting a candidate discarded its text");

    const auto retranslation = c.newDialogueSnapshot({}, {}, originalId);
    require(retranslation.value("line").toMap().value("text").toString().isEmpty()
        && retranslation.value("line").toMap().value("translationStatus") == "candidate",
        "Retranslation did not start a separate blank candidate");
    require(c.saveDialogueLine(retranslation, values("Revised translation", "English")), c.errorMessage());
    const auto thirdId = id(c.dialogueLines(), 3);
    require(c.saveDialogueLine(c.dialogueLineSnapshot(originalId), values("更新后的原句", "中文")), c.errorMessage());
    require(view(c, thirdId).value("translationStale").toBool()
        && view(c, thirdId).value("translationStatus") == "candidate"
        && !c.setDialogueTranslationStatus(c.dialogueLineSnapshot(thirdId), "accepted"),
        "Stale translation candidate was accepted");
    require(c.saveDialogueLine(c.dialogueLineSnapshot(thirdId), values("Revised translation", "English"), true), c.errorMessage());
    require(!view(c, thirdId).value("translationStale").toBool()
        && view(c, thirdId).value("translationStatus") == "candidate", "Reviewed candidate did not return to pending review");
    require(c.setDialogueTranslationStatus(c.dialogueLineSnapshot(thirdId), "accepted"), c.errorMessage());

    const QVariantMap settings{{"purpose", "length_limited"}, {"characterLimit", 2}, {"targetDurationMilliseconds", 100}};
    const auto fit = c.dialogueTranslationFit(c.dialogueLineSnapshot(thirdId), QString::fromUtf8("A👩‍💻中文"), settings);
    require(fit.value("valid").toBool() && fit.value("characterCount").toInt() == 4
        && fit.value("overflowUtf16Index").toInt() == 6 && fit.value("readingOverTarget").toBool()
        && fit.value("recordedMilliseconds").toLongLong() == 0, "Translation fit lost grapheme boundaries or claimed actual voice duration");
    auto translationValues = values("Revised translation", "English");
    translationValues.insert("translationSettings", settings);
    require(c.saveDialogueLine(c.dialogueLineSnapshot(thirdId), translationValues), c.errorMessage());
    require(view(c, thirdId).value("translationSettings").toMap() == settings
        && view(c, thirdId).value("translationStatus") == "candidate", "Translation purpose did not persist or invalidate acceptance");
    auto badSettings = settings;
    badSettings.insert("characterLimit", "2");
    translationValues.insert("translationSettings", badSettings);
    const auto preserved = c.dialogueLineSnapshot(thirdId);
    require(!c.saveDialogueLine(preserved, translationValues) && c.dialogueLineSnapshot(thirdId) == preserved,
        "Invalid translation settings mutated the candidate");
    require(!c.dialogueTranslationFit(c.newDialogueSnapshot(), "original", settings).value("valid").toBool(),
        "Original dialogue accepted translation fit settings");
    require(c.setDialogueTranslationStatus(c.dialogueLineSnapshot(thirdId), "accepted"), c.errorMessage());

    auto legacy = view(c, thirdId);
    legacy.remove("translationStatus");
    for (const auto& key : {"currentSource", "sourceStatus", "currentOriginalText", "translationStale",
                            "characterMissing", "characterName", "voiceSettings"}) legacy.remove(key);
    DialogueLineDraft decoded;
    QString decodeError;
    require(decodeDialogueLine(legacy, &decoded, &decodeError) && decoded.translationStatus == "accepted",
        "Legacy translated dialogue did not retain its accepted behavior: " + decodeError);
    const auto path = c.currentProjectPath();
    save(c);
    require(c.closeProject() && c.openProject(path), c.errorMessage());
    require(view(c, firstId).value("translationStatus") == "candidate"
        && view(c, secondId).value("translationStatus") == "rejected"
        && view(c, thirdId).value("translationStatus") == "accepted",
        "Translation decision states did not persist after reopening");
    require(view(c, thirdId).value("translationSettings").toMap() == settings,
        "Translation purpose and limits did not persist after reopening");
}

void verifyStructureAndPackages()
{
    QTemporaryDir root;
    ProjectController c;
    require(c.setLibraryRoot(root.path()) && c.createProject("Dialogue structure", {}, "series")
        && c.createBibleItem("character", "Actor", {}) && c.createScene() && c.createScene(), c.errorMessage());
    const auto character = id(c.bibleItems()), firstEpisode = c.currentEpisodeId(), block = id(c.scriptBlocks());
    const auto secondScene = id(c.scenes(), 1);
    require(c.updateScriptBlock(block, "dialogue", "Source second scene") && c.setScriptBlockScene(block, secondScene), c.errorMessage());
    require(c.saveDialogueLine(c.newDialogueSnapshot(block), values("Source second scene", "中文", character)), c.errorMessage());
    const auto original = id(c.dialogueLines());
    require(c.saveDialogueLine(c.newDialogueSnapshot({}, {}, original), values("Translated", "English", character)), c.errorMessage());
    require(c.createScriptVersion("English", "translation"), c.errorMessage());
    const auto version = c.scriptVersions().last().toMap();
    const auto versionId = version.value("id").toString();
    const auto versionBlockId = id(version.value("blocks").toList());
    require(c.saveDialogueLine(c.newDialogueSnapshot(versionBlockId, versionId), values("From version", "English", character)), c.errorMessage());
    const auto versionLine = id(c.dialogueLines(), 2);
    require(c.duplicateEpisode(firstEpisode), c.errorMessage());
    save(c);
    require(c.dialogueLines().size() == 3, "Copy lost lines");
    for (const auto& value : c.dialogueLines()) {
        const auto line = value.toMap();
        require(line.value("sourceStatus") == "current" && line.value("id") != original
            && line.value("id") != versionLine, "Copy kept wrong source or line identity");
    }
    require(c.removeEpisode(c.currentEpisodeId()) && c.selectEpisode(firstEpisode), c.errorMessage());
    require(c.applyStoryStructure(c.storyStructureSnapshot(), "split_episode", firstEpisode, secondScene), c.errorMessage());
    require(c.dialogueLines().size() == 1 && id(c.dialogueLines()) == versionLine, "Historical version moved on split");
    const auto secondEpisode = id(c.episodes(), 1);
    require(c.selectEpisode(secondEpisode) && c.dialogueLines().size() == 2 && id(c.dialogueLines()) == original, "Split lost original/translation relation");
    require(c.selectEpisode(firstEpisode) && c.applyStoryStructure(c.storyStructureSnapshot(), "merge_episode", firstEpisode, {}), c.errorMessage());
    require(c.dialogueLines().size() == 3, "Merge lost dialogue");
    const auto path = c.currentProjectPath();
    save(c);
    require(c.closeProject(), c.errorMessage());
    QString error;
    ProjectRepository repository;
    ProjectInfo source;
    require(repository.setLibraryRoot(root.path(), &error) && repository.openProject(path, &source, &error), error);
    repository.closeProject();
    for (int mode = 0; mode < 4; ++mode) {
        ProjectPackageContents contents;
        contents.storyAndScript = mode != 1;
        contents.creativeBible = mode != 2;
        contents.versions = mode != 3;
        const auto package = root.filePath(QString::number(mode) + ".sfpackage");
        ProjectInfo restored;
        require(ProjectPackageService::createPackage(source, package, contents, &error)
            && ProjectPackageService::restorePackage(package, root.path(), &restored, &error), error);
        require(c.openProject(restored.path), c.errorMessage());
        require(c.dialogueLines().size() == (mode == 1 ? 0 : mode == 3 ? 2 : 3), "Package scope leaked or dropped dialogue");
        if (mode == 2) for (const auto& line : c.dialogueLines()) require(line.toMap().value("characterId").toString().isEmpty(), "Excluded character link leaked");
        if (mode == 1) require(!QJsonDocument::fromVariant(c.projectHistory()).toJson().contains("Source second scene"), "Excluded dialogue leaked via history");
        require(c.closeProject(), c.errorMessage());
    }
}

void verifyVersionScopedBlockIdentity()
{
    QTemporaryDir root;
    ProjectController c;
    require(c.setLibraryRoot(root.path()) && c.createProject("Version identities", {}, "series"), c.errorMessage());
    require(c.updateScriptBlock(id(c.scriptBlocks()), "dialogue", "Original text")
        && c.createScriptVersion("English", "translation"), c.errorMessage());
    const auto versions = c.scriptVersions();
    const auto originalVersion = id(versions), translatedVersion = id(versions, 1);
    const auto sharedBlock = id(versions[0].toMap().value("blocks").toList());
    const auto path = c.currentProjectPath();
    save(c);
    require(c.closeProject(), c.errorMessage());
    db(QDir(path).filePath("project.sqlite"), [&](auto& database) {
        QSqlQuery q(database);
        q.prepare("UPDATE script_versions SET script_blocks_json=json_set(script_blocks_json,'$[0].id',?) WHERE version_id=?");
        q.addBindValue(sharedBlock); q.addBindValue(translatedVersion);
        require(q.exec(), q.lastError().text());
    });
    require(c.openProject(path), c.errorMessage());
    require(c.saveDialogueLine(c.newDialogueSnapshot(sharedBlock, originalVersion), values("First version"))
        && c.saveDialogueLine(c.newDialogueSnapshot(sharedBlock, translatedVersion), values("Second version", "English"))
        && c.duplicateEpisode(c.currentEpisodeId()), c.errorMessage());
    save(c);
    require(c.dialogueLines().size() == 2, "Copied version dialogue missing");
    for (const auto& line : c.dialogueLines())
        require(line.toMap().value("sourceStatus") == "current", "Version-local block identity mapped to another version");
}

void verifyMigrationAndCorruption()
{
    QTemporaryDir root;
    ProjectController c;
    require(c.setLibraryRoot(root.path()) && c.createProject("Dialogue migration", {}), c.errorMessage());
    const auto path = c.currentProjectPath(), database = QDir(path).filePath("project.sqlite");
    require(c.closeProject(), c.errorMessage());
    db(database, [](auto& database) { sql(database, "DROP TABLE IF EXISTS voice_authorizations"); sql(database, "DROP TABLE sound_cues"); sql(database, "DROP TABLE dialogue_lines"); sql(database, "DROP TABLE IF EXISTS edit_sequence_history"); sql(database, "DROP TABLE IF EXISTS edit_sequence_versions"); sql(database, "DROP TABLE IF EXISTS subtitle_tracks"); sql(database, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(database, "PRAGMA user_version=24"); });
    require(c.openProject(path) && c.dialogueLines().isEmpty() && c.closeProject(), c.errorMessage());
    const auto backups = QDir(QDir(path).filePath("backups/migrations")).entryInfoList({"before-schema-25-*.sqlite"}, QDir::Files);
    require(backups.size() == 1, "Migration missing backup");
    db(backups.first().absoluteFilePath(), [](auto& database) { QSqlQuery q(database); require(q.exec("PRAGMA user_version") && q.next() && q.value(0).toInt() == 24 && !database.tables().contains("dialogue_lines"), "Backup not original schema"); });
    db(database, [](auto& database) { sql(database, "DROP TABLE IF EXISTS edit_sequence_history"); sql(database, "DROP TABLE IF EXISTS edit_sequence_versions"); sql(database, "DROP TABLE IF EXISTS subtitle_tracks"); sql(database, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(database, "PRAGMA user_version=24"); });
    const auto before = bytes(database);
    require(!c.openProject(path) && bytes(database) == before, "Conflicting migration changed original");
    db(database, [](auto& database) { sql(database, "DROP TABLE IF EXISTS voice_authorizations"); sql(database, "DROP TABLE sound_cues"); sql(database, "DROP TABLE dialogue_lines"); });
    require(c.openProject(path) && c.saveDialogueLine(c.newDialogueSnapshot(), values("Manual narration")) && c.closeProject(), c.errorMessage());
    db(database, [](auto& database) { sql(database, "UPDATE dialogue_lines SET data_json=json_set(data_json,'$.delivery.tone',5)"); });
    const auto corrupt = bytes(database);
    require(!c.openProject(path) && bytes(database) == corrupt, "Corrupt dialogue accepted or changed");
}
} // 匿名命名空间

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName("SceneForgeTests");
    QCoreApplication::setApplicationName("DialogueLineTests");
    try {
        verifyEditingAndSources(); verifyTranslationCandidateDecisions(); verifyStructureAndPackages(); verifyVersionScopedBlockIdentity(); verifyMigrationAndCorruption();
        std::cout << "Dialogue editing, translation decisions, languages, stale sources, atomic saves, structure, packages and migration passed.\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
