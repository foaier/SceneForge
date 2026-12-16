#include "../src/project/projectcontroller.h"
#include "../src/project/projectpackageservice.h"
#include "../src/project/trustcatalog.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QFile>
#include <QDir>
#include <QJsonDocument>
#include <iostream>
#include <stdexcept>
using namespace sceneforge::project;
namespace {
void require(bool value, const QString& message) { if (!value) throw std::runtime_error(message.toStdString()); }
void test()
{
    QTemporaryDir root; ProjectController c;
    require(c.setLibraryRoot(root.path()) && c.createProject("Trust package", "", "series"), c.errorMessage());
    QString textKey;
    for (const auto& value : c.trustAssets()) if (value.toMap().value("kind") == "text") { textKey = value.toMap().value("key").toString(); break; }
    require(!textKey.isEmpty(), "fixture has no text");
    auto rights = defaultTrustRights(); rights["owner"] = "User declared owner"; rights["notes"] = "excluded note";
    require(c.saveTrustRights(c.trustAssetSnapshot(textKey), rights), c.errorMessage());
    require(c.runTrustRiskReview().value("current").toBool(), c.errorMessage());
    const auto path = c.currentProjectPath(); require(c.closeProject(), c.errorMessage());
    ProjectRepository repository; ProjectInfo info; QString error;
    require(repository.setLibraryRoot(root.path(), &error) && repository.openProject(path, &info, &error), error); repository.closeProject();
    ProjectPackageContents contents; contents.notes = false; contents.sourceReport = false; contents.rightsReport = true; contents.checkReport = false;
    const auto package = root.filePath("selected.sfpackage");
    require(ProjectPackageService::createPackage(info, package, contents, &error), error);
    require(!QFile::exists(QDir(package).filePath("trust-reports/sources.json")) && !QFile::exists(QDir(package).filePath("trust-reports/checks.json")), "unselected report included");
    QFile report(QDir(package).filePath("trust-reports/rights.json")); require(report.open(QIODevice::ReadOnly), "rights report absent");
    const auto bytes = report.readAll(); require(bytes.contains("User declared owner") && !bytes.contains("excluded note"), "report scope wrong");
    ProjectInfo restored; require(ProjectPackageService::restorePackage(package, root.path(), &restored, &error), error);
    require(c.openProject(restored.path), c.errorMessage());
    const auto snapshot = c.trustAssetSnapshot(textKey);
    require(snapshot.value("ready").toBool(), "selected object not restored");
    const auto actual = snapshot.value("asset").toMap().value("userDeclaration").toMap();
    require(actual.value("owner") == "User declared owner" && actual.value("notes").toString().isEmpty(), "partial package lost current rights or leaked note");
    require(snapshot.value("asset").toMap().value("needsReview").toBool(), "restored object reused review");
    require(!c.trustRiskWorkspace().value("current").toBool(), "mixed-scope review reused");
    require(c.closeProject(), c.errorMessage());
    contents.storyAndScript = false; contents.notes = true;
    const auto noScript = root.filePath("no-script.sfpackage");
    require(ProjectPackageService::createPackage(info, noScript, contents, &error), error);
    QFile noScriptReport(QDir(noScript).filePath("trust-reports/rights.json")); require(noScriptReport.open(QIODevice::ReadOnly), "report missing");
    require(!noScriptReport.readAll().contains("User declared owner"), "excluded text rights leaked");
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QCoreApplication::setOrganizationName("SceneForgeTests"); QCoreApplication::setApplicationName("TrustPackage");
    try { test(); std::cout << "Trust package tests passed\n"; return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
