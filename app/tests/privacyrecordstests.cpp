#include "../src/project/projectcontroller.h"
#include <QCoreApplication>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QUuid>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlError>
#include <QDir>
#include "../src/project/projectlifecycleservice.h"
#include <iostream>
#include <stdexcept>

using namespace sceneforge::project;
namespace {
void require(bool ok, const QString& message) { if (!ok) throw std::runtime_error(message.toStdString()); }
QString prepare(ProjectController& c, bool local = false)
{
    const QVariantMap manifest{{"networkScope", local ? "local" : "external"},
        {"sources", QVariantList{QVariantMap{{"type", "project"}, {"id", c.currentProjectId()}, {"title", "Selected text"}}}},
        {"dataHandlingNote", "Retention unknown; deletion channel unknown"}};
    const auto task = c.prepareAiTask({{"operation", "story_development"}, {"targetType", "project"}, {"targetId", c.currentProjectId()},
        {"serviceId", QUuid::createUuid().toString(QUuid::WithoutBraces)}, {"serviceName", "Fixture service"},
        {"endpoint", local ? "http://127.0.0.1:12345" : "https://provider.example/v1"}, {"model", "fixture"},
        {"contextManifestJson", QString::fromUtf8(QJsonDocument::fromVariant(manifest).toJson(QJsonDocument::Compact))},
        {"requestText", "Synthetic request, never sent to a service"}, {"systemInstruction", "Synthetic instruction"}});
    require(!task.isEmpty(), c.errorMessage()); return task;
}
void lifecycle()
{
    QTemporaryDir root; ProjectController c;
    require(c.setLibraryRoot(root.path()) && c.createProject("Privacy", "Original story", "series"), c.errorMessage());
    const auto task = prepare(c), local = prepare(c, true);
    require(c.externalSendRecords().size() == 1, "loopback included as external service");
    require(!c.previewSendRecordCleanup({task}).value("ready").toBool(), "pending request could be deleted");
    require(c.setAiTaskRunning(task), c.errorMessage());
    const auto running = c.externalSendRecords().first().toMap();
    require(!running.value("attemptedAt").toString().isEmpty() && running.value("sources").toList().size() == 1
        && running.value("requestText").toString().contains("never sent"), "send time or scope missing");
    require(!c.previewSendRecordCleanup({task}).value("ready").toBool(), "running request could be deleted");
    require(c.completeAiTask(task, "Candidate only", {}), c.errorMessage());
    const auto preview = c.previewSendRecordCleanup({task}); require(preview.value("ready").toBool(), "cleanup not ready");
    require(preview.value("notice").toString().contains(QStringLiteral("不会删除第三方")), "remote copy notice missing");
    require(!c.clearSendRecords(preview, false) && c.externalSendRecords().size() == 1, "implicit deletion accepted");
    require(c.updateAiTaskCandidate(task, "Changed candidate"), c.errorMessage());
    require(!c.clearSendRecords(preview, true), "stale deletion accepted");
    const auto projectStory = c.currentProjectStory();
    require(c.clearSendRecords(c.previewSendRecordCleanup({task}), true), c.errorMessage());
    require(c.externalSendRecords().isEmpty() && !c.aiTask(local).isEmpty() && c.currentProjectStory() == projectStory, "cleanup modified unrelated records or story");
    const auto path = c.currentProjectPath(); require(c.closeProject() && c.openProject(path), c.errorMessage());
    require(c.externalSendRecords().isEmpty() && c.aiTask(task).isEmpty() && !c.aiTask(local).isEmpty(), "cleanup did not persist");
    require(!c.previewSendRecordCleanup({local}).value("ready").toBool(), "external cleanup accepted local task");
}
void acceptedProvenanceAndFailure()
{
    QTemporaryDir root; ProjectController c;
    require(c.setLibraryRoot(root.path()) && c.createProject("Privacy provenance", "Original story", "series"), c.errorMessage());
    const auto task = prepare(c); require(c.setAiTaskRunning(task), c.errorMessage());
    require(c.completeAiTask(task, R"({"theme":"Generated theme","storySynopsis":"Generated story"})", {}), c.errorMessage());
    require(c.acceptAiTask(task), c.errorMessage());
    const auto key = "project:" + c.currentProjectId();
    auto observed = c.trustAssetSnapshot(key).value("asset").toMap().value("observed").toMap();
    require(observed.value("origin") == "ai_generated" && observed.value("service") == "Fixture service", "accepted provenance missing");
    const auto preview = c.previewSendRecordCleanup({task});
    const auto database = QDir(c.currentProjectPath()).filePath("project.sqlite");
    const auto mutate = [&](const QString& sql) {
        const auto name = QUuid::createUuid().toString();
        { auto db = QSqlDatabase::addDatabase("QSQLITE", name); db.setDatabaseName(database); require(db.open(), "open fixture");
          QSqlQuery q(db); require(q.exec(sql), q.lastError().text()); db.close(); }
        QSqlDatabase::removeDatabase(name);
    };
    mutate("CREATE TRIGGER deny_cleanup BEFORE DELETE ON ai_generation_tasks BEGIN SELECT RAISE(ABORT,'fixture failure'); END");
    require(!c.clearSendRecords(preview, true) && !c.aiTask(task).isEmpty(), "failed cleanup changed task");
    mutate("DROP TRIGGER deny_cleanup");
    require(c.clearSendRecords(c.previewSendRecordCleanup({task}), true), c.errorMessage());
    observed = c.trustAssetSnapshot(key).value("asset").toMap().value("observed").toMap();
    require(observed.value("origin") == "ai_generated" && observed.value("service") == "Fixture service", "cleanup erased adopted provenance");
    require(!QJsonDocument::fromVariant(observed).toJson().contains("Synthetic request"), "request body retained as provenance");
    const auto other = prepare(c); require(c.cancelAiTask(other), c.errorMessage());
    const auto path = c.currentProjectPath(); require(c.closeProject(), c.errorMessage());
    QString error; const auto removal = ProjectLifecycleService::removalPreview(root.path(), path, &error);
    require(removal.value("externalSendRecordCount").toInt() == 1 && removal.value("privacyNotice").toString().contains(QStringLiteral("第三方")), error);
    require(removal.value("externalSendRecords").toList().first().toMap().value("deletionChannel") == QStringLiteral("未知"), "unknown deletion channel hidden");
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QCoreApplication::setOrganizationName("SceneForgeTests"); QCoreApplication::setApplicationName("PrivacyRecords");
    try { lifecycle(); acceptedProvenanceAndFailure(); std::cout << "Privacy record tests passed\n"; return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
