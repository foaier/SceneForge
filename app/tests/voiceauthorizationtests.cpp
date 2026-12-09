#include "../src/project/projectcontroller.h"
#include "../src/project/projectpackageservice.h"
#include "../src/media/dialogueaudiocontroller.h"
#include "wavefixture.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QSettings>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>
#include <algorithm>
#include <iostream>
#include <stdexcept>
using namespace sceneforge;
namespace {
void require(bool ok, const QString& message) { if (!ok) throw std::runtime_error(message.toStdString()); }
void waitFor(const std::function<bool()>& predicate)
{
    QElapsedTimer time; time.start();
    while (!predicate() && time.elapsed() < 15000) { QEventLoop loop; QTimer::singleShot(10, &loop, &QEventLoop::quit); loop.exec(); }
    require(predicate(), "async timeout");
}
void db(const QString& path, const std::function<void(QSqlDatabase&)>& action)
{
    const auto name = QUuid::createUuid().toString();
    { auto d = QSqlDatabase::addDatabase("QSQLITE", name); d.setDatabaseName(path); require(d.open(), d.lastError().text()); action(d); d.close(); }
    QSqlDatabase::removeDatabase(name);
}
void sql(QSqlDatabase& d, const QString& command) { QSqlQuery q(d); require(q.exec(command), q.lastError().text()); }
QVariantMap terms()
{
    auto t = project::defaultVoiceAuthorizationTerms();
    t["name"] = "Test voice"; t["owner"] = "Fixture owner"; t["relationship"] = "self"; t["source"] = "Self recorded";
    t["evidence"] = "Owner declaration"; t["usageScope"] = "This project only"; t["purposes"] = QVariantList{QString("dialogue")}; t["noExpiry"] = true;
    return t;
}
void lifecycle()
{
    QTemporaryDir root; project::ProjectController c; media::DialogueAudioController audio(&c);
    require(c.setLibraryRoot(root.path()) && c.createProject("Voice authorization", {}, "series"), c.errorMessage());
    auto t = terms(); t["owner"] = "";
    require(c.saveVoiceAuthorization(c.voiceAuthorizationSnapshot(), t), c.errorMessage());
    const auto id = c.voiceAuthorizations().first().toMap().value("id").toString();
    require(!c.confirmVoiceAuthorization(c.voiceAuthorizationSnapshot(id), false), "implicit confirmation allowed");
    require(!c.confirmVoiceAuthorization(c.voiceAuthorizationSnapshot(id), true), "missing owner confirmed");
    require(!c.checkVoiceAuthorization(id, "dialogue", false).value("allowed").toBool(), "unconfirmed allowed");
    t = terms(); require(c.saveVoiceAuthorization(c.voiceAuthorizationSnapshot(id), t) && c.confirmVoiceAuthorization(c.voiceAuthorizationSnapshot(id), true), c.errorMessage());
    require(c.checkVoiceAuthorization(id, "dialogue", false).value("allowed").toBool()
        && !c.checkVoiceAuthorization(id, "music", false).value("allowed").toBool()
        && !c.checkVoiceAuthorization(id, "dialogue", true).value("allowed").toBool(), "purpose or commercial unknown allowed");
    const auto stale = c.voiceAuthorizationSnapshot(id);
    t["usageScope"] = "Updated scope"; require(c.saveVoiceAuthorization(stale, t), c.errorMessage());
    require(!c.confirmVoiceAuthorization(stale, true) && !c.checkVoiceAuthorization(id, "dialogue", false).value("allowed").toBool(), "old consent reused");
    require(c.saveVoiceAuthorization(c.voiceAuthorizationSnapshot(id), terms()) && !c.checkVoiceAuthorization(id, "dialogue", false).value("allowed").toBool(), "restoring terms auto-confirms");
    t = terms(); t["noExpiry"] = false; t["expiresAt"] = QDateTime::currentDateTimeUtc().addDays(-1).toString(Qt::ISODateWithMs);
    require(c.saveVoiceAuthorization(c.voiceAuthorizationSnapshot(id), t) && !c.confirmVoiceAuthorization(c.voiceAuthorizationSnapshot(id), true), "expired confirmed");
    t["expiresAt"] = QDateTime::currentDateTimeUtc().addDays(1).toString(Qt::ISODateWithMs);
    require(c.saveVoiceAuthorization(c.voiceAuthorizationSnapshot(id), t) && c.confirmVoiceAuthorization(c.voiceAuthorizationSnapshot(id), true), c.errorMessage());
    project::VoiceAuthorizationDraft record; QString error;
    require(project::decodeVoiceAuthorization(c.voiceAuthorizationSnapshot(id).value("record").toMap(), &record, &error), error);
    require(project::evaluateVoiceAuthorization(record, "dialogue", false, QDateTime::currentDateTimeUtc().addDays(2)).value("status") == "expired", "time did not expire");
    const auto file = root.filePath("voice.wav"); require(writeSilentWave(file), "fixture");
    require(c.saveDialogueLine(c.newDialogueSnapshot(), {{"text", "Test"}, {"language", "中文"}, {"speakerKind", "narration"}, {"characterId", ""}, {"delivery", QVariantMap{}}}), c.errorMessage());
    const auto line = c.dialogueLines().first().toMap().value("id").toString();
    require(audio.importRecording(line, QUrl::fromLocalFile(file), "Voice", "Owner", "authorized", "Fixture"), audio.message());
    waitFor([&] { return !audio.busy(); }); require(audio.status() == "completed", audio.message());
    const auto candidate = c.dialogueAudioSnapshot(line).value("candidates").toList().first().toMap(); const auto assetId = candidate.value("assetId").toString();
    require(c.editDialogueAudio(c.dialogueAudioSnapshot(line), candidate.value("id").toString(), {{"status", "accepted"}}), c.errorMessage());
    require(c.linkVoiceAuthorizationAsset(c.voiceAuthorizationSnapshot(id), assetId), c.errorMessage());
    require(c.voiceAuthorizations().first().toMap().value("assets").toList().first().toMap().value("needsReview").toBool(), "dialogue-only scope silently allowed narration asset");
    const auto beforeAudio = c.dialogueAudioSnapshot(line);
    require(c.revokeVoiceAuthorization(c.voiceAuthorizationSnapshot(id), "Owner withdrew permission"), c.errorMessage());
    auto view = c.voiceAuthorizations().first().toMap();
    require(c.checkVoiceAuthorization(id, "dialogue", false).value("status") == "revoked"
        && view.value("assets").toList().first().toMap().value("needsReview").toBool()
        && view.value("assets").toList().first().toMap().value("locations").toList().size() == 1
        && c.dialogueAudioSnapshot(line) == beforeAudio, "revoke did not mark asset or destroyed audio");
    const auto findings = c.dialogueAudioReview("中文").value("findings").toList();
    const auto plan = c.soundMixSnapshot("中文"); const auto issues = plan.value("issues").toList();
    require(std::any_of(findings.cbegin(), findings.cend(), [](const auto& v) { return v.toMap().value("rule") == "voice_authorization"; })
        && plan.value("ready").toBool() && std::any_of(issues.cbegin(), issues.cend(), [](const auto& v) { return v.toMap().value("detail").toString().contains("声音授权需复核"); }),
        "withdrawal missing from review/mix or blocks retained playback");
    t["usageScope"] = "Different use"; require(c.saveVoiceAuthorization(c.voiceAuthorizationSnapshot(id), t), c.errorMessage());
    require(c.checkVoiceAuthorization(id, "dialogue", false).value("status") == "revoked", "edit bypassed withdrawal");
    require(c.confirmVoiceAuthorization(c.voiceAuthorizationSnapshot(id), true), c.errorMessage());
    require(c.voiceAuthorizations().first().toMap().value("assets").toList().first().toMap().value("needsReview").toBool(), "new consent hid prior scope impact");
    const auto path = c.currentProjectPath(), database = QDir(path).filePath("project.sqlite");
    const auto before = c.voiceAuthorizationSnapshot(id);
    db(database, [](auto& d) { sql(d, "CREATE TRIGGER deny_authorization BEFORE INSERT ON voice_authorizations BEGIN SELECT RAISE(ABORT,'fixture failure'); END"); });
    require(!c.revokeVoiceAuthorization(before, "Failed withdrawal") && c.voiceAuthorizationSnapshot(id) == before, "failed save changed authorization");
    db(database, [](auto& d) { sql(d, "DROP TRIGGER deny_authorization"); });
    require(c.closeProject() && c.openProject(path) && c.voiceAuthorizationSnapshot(id) == before, "reopen failed");
    require(audio.preview(line, candidate.value("id").toString()), audio.message()); waitFor([&] { return !audio.busy(); }); require(audio.status() == "completed", audio.message());
    require(c.closeProject(), c.errorMessage());
    project::ProjectRepository repository; project::ProjectInfo info;
    require(repository.setLibraryRoot(root.path(), &error) && repository.openProject(path, &info, &error), error); repository.closeProject();
    for (int mode = 0; mode < 4; ++mode) {
        project::ProjectPackageContents contents; contents.storyAndScript = mode != 1; contents.creativeBible = mode != 2; contents.media = mode != 3;
        const auto package = root.filePath(QString::number(mode) + ".sfpackage"); project::ProjectInfo restored;
        require(project::ProjectPackageService::createPackage(info, package, contents, &error)
            && project::ProjectPackageService::restorePackage(package, root.path(), &restored, &error) && c.openProject(restored.path), error + c.errorMessage());
        require(c.voiceAuthorizations().size() == (mode == 1 || mode == 2 ? 0 : 1), "package consent privacy scope");
        if (mode == 0 || mode == 3) require(!c.checkVoiceAuthorization(id, "dialogue", false).value("allowed").toBool(), "new project identity inherited consent without review");
        require(c.closeProject(), c.errorMessage());
    }
    std::cout << "PASS explicit consent, stale drafts, scope/expiry/commercial guards, withdrawal, linked assets, failed-save rollback, reopen and package scopes\n";
}
void migration()
{
    QTemporaryDir root; project::ProjectController c; require(c.setLibraryRoot(root.path()) && c.createProject("v27", {}), c.errorMessage());
    const auto path = c.currentProjectPath(), database = QDir(path).filePath("project.sqlite"); require(c.closeProject(), c.errorMessage());
    db(database, [](auto& d) { sql(d, "DROP TABLE voice_authorizations"); sql(d, "DROP TABLE IF EXISTS edit_sequence_history"); sql(d, "DROP TABLE IF EXISTS edit_sequence_versions"); sql(d, "DROP TABLE IF EXISTS subtitle_tracks"); sql(d, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(d, "PRAGMA user_version=27"); });
    require(c.openProject(path) && c.voiceAuthorizations().isEmpty() && c.closeProject(), c.errorMessage());
    require(!QDir(QDir(path).filePath("backups/migrations")).entryList({"before-schema-28-*.sqlite"}, QDir::Files).isEmpty(), "migration backup missing");
    db(database, [](auto& d) { sql(d, "DROP TABLE IF EXISTS edit_sequence_history"); sql(d, "DROP TABLE IF EXISTS edit_sequence_versions"); sql(d, "DROP TABLE IF EXISTS subtitle_tracks"); sql(d, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(d, "PRAGMA user_version=27"); });
    QFile file(database); require(file.open(QIODevice::ReadOnly), "database read"); const auto original = file.readAll(); file.close();
    require(!c.openProject(path), "unknown existing table overwritten");
    require(file.open(QIODevice::ReadOnly) && file.readAll() == original, "failed migration changed original"); file.close();
    db(database, [](auto& d) { sql(d, "DROP TABLE voice_authorizations"); });
    require(c.openProject(path), c.errorMessage());
    require(c.saveVoiceAuthorization(c.voiceAuthorizationSnapshot(), terms()) && c.closeProject(), c.errorMessage());
    db(database, [](auto& d) { sql(d, "UPDATE voice_authorizations SET data_json='{}'"); });
    require(!c.openProject(path), "damaged authorization silently loaded");
    std::cout << "PASS v27 migration backup, conflicting table original unchanged and corrupt authorization rejection\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir settings;
    QCoreApplication::setOrganizationName("SceneForgeTests"); QCoreApplication::setApplicationName("VoiceAuthorizationTests");
    QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path()); QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, settings.path());
    try { lifecycle(); migration(); return 0; } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
