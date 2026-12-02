#include "../src/documents/importreviewmodel.h"
#include "../src/documents/documentimportcontroller.h"
#include "../src/project/projectcontroller.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTimer>
#include <iostream>
#include <functional>
#include <stdexcept>

using namespace sceneforge::documents;
using sceneforge::project::ProjectController;
namespace {
void require(bool ok, const QString& error) { if (!ok) throw std::runtime_error(error.toStdString()); }
QVariantMap row(const QString& text)
{
    return {{"original", text}, {"text", text}, {"type", "unstructured_text"}, {"included", true},
        {"reviewed", false}, {"episodeId", "episode"}, {"location", "第 1 段"}, {"notice", "原转换说明"}};
}
void verifyCandidates()
{
    ImportReviewModel model;
    auto protectedRow = row(QStringLiteral("外景 车站 - 夜")); protectedRow.insert("reviewed", true);
    auto excluded = row(QStringLiteral("小明：不应加入")); excluded.insert("included", false);
    auto special = row(QStringLiteral("小明：有修订")); special.insert("special", true);
    model.setBlocks({row(QStringLiteral("内景：车站 — 夜")), row(QStringLiteral("小明：你好🙂 <tag>")),
        row(QStringLiteral("旁白：十年以后")), row(QStringLiteral("CUT TO:")), row(QStringLiteral("作者：某人")),
        protectedRow, excluded, special, row(QStringLiteral("普通文字\n内景 车站 - 夜"))});
    const auto original = model.blocks();
    auto preview = model.structureSuggestions();
    require(preview.value("suggestions").toList().size() == 4 && model.blocks() == original, "preview changed input or guessed uncertain text");
    require(!model.applyStructureSuggestions(preview, {1, 4}) && model.blocks() == original, "invalid selection partially changed rows");
    require(!model.applyStructureSuggestions(preview, {1, 1}) && !model.applyStructureSuggestions(preview, {0.5}), "invalid row accepted");
    auto changed = preview; changed.insert("suggestions", QVariantList{});
    require(!model.applyStructureSuggestions(changed, {0}), "tampered preview accepted");
    model.review(4, true);
    require(!model.applyStructureSuggestions(preview, {0}), "stale preview accepted");
    preview = model.structureSuggestions();
    require(model.applyStructureSuggestions(preview, {0, 1}), "valid selection failed");
    require(model.rowCount() == 10 && model.block(0).value("type") == "scene_heading"
        && model.block(1).value("type") == "character" && model.block(2).value("type") == "dialogue"
        && model.block(2).value("text") == QStringLiteral("你好🙂 <tag>")
        && model.block(1).value("original") == original[1].toMap().value("original")
        && model.block(2).value("original") == original[1].toMap().value("original")
        && model.block(2).value("notice").toString().contains(QStringLiteral("原转换说明"))
        && !model.block(2).value("reviewed").toBool() && model.block(3).value("type") == "unstructured_text", "selected structure or original evidence lost");
    require(!model.applyStructureSuggestions(preview, {0, 1}), "preview applied twice");
    QVariantList many;
    for (int i = 0; i < 5000; ++i) many.append(row(QStringLiteral("小明：你好")));
    model.setBlocks(many);
    require(!model.applyStructureSuggestions(model.structureSuggestions(), {0}) && model.rowCount() == 5000, "limit caused partial change");
}
void waitFor(const std::function<bool()>& done)
{
    QElapsedTimer timer; timer.start();
    while (!done() && timer.elapsed() < 10000) {
        QEventLoop loop; QTimer::singleShot(10, &loop, &QEventLoop::quit); loop.exec();
    }
    require(done(), "async timeout");
}
void verifyWorkflow()
{
    QTemporaryDir root;
    ProjectController project;
    require(project.setLibraryRoot(root.path()) && project.createProject("Structure import", {}), project.errorMessage());
    DocumentImportController importer(&project);
    const QString source = QStringLiteral(DOCUMENT_FIXTURES "/docx/representative.docx");
    QFile file(source); require(file.open(QIODevice::ReadOnly), "fixture");
    const auto hash = QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256); file.close();
    require(importer.begin(QUrl::fromLocalFile(source)), importer.errorMessage());
    waitFor([&] { return importer.state() != "reading"; });
    require(importer.state() == "review" && importer.reviewModel()->rowCount() >= 2, importer.errorMessage());
    auto* model = importer.reviewModel();
    // 使用实际读取结果的校正副本；测试用户编辑后识别，不替换原始来源文字。
    require(model->edit(0, "unstructured_text", QStringLiteral("内景 车站 - 夜"), true)
        && model->edit(1, "unstructured_text", QStringLiteral("小明：你好🙂"), true), "prepare review");
    const auto original = model->block(1).value("original");
    importer.setAcknowledged(true);
    require(model->applyStructureSuggestions(model->structureSuggestions(), {0, 1})
        && !importer.acknowledged() && !importer.canConfirm() && project.scriptText().isEmpty(), "suggestion bypassed confirmation");
    const auto expected = model->blocks();
    require(importer.suspend(), importer.errorMessage());
    const auto drafts = importer.savedDrafts(); require(drafts.size() == 1, "draft missing");
    require(importer.resume(drafts[0].toMap().value("id").toString()) && model->blocks() == expected
        && model->block(2).value("original") == original, "draft lost structure evidence");
    model->reviewAll(); importer.setAcknowledged(true);
    require(importer.confirm(), importer.errorMessage());
    require(project.scenes().size() >= 1 && project.scriptText().contains(QStringLiteral("你好🙂"))
        && project.documentImports().size() == 1 && project.bibleItems().isEmpty(), "confirmation lost script or invented bible");
    const auto path = project.currentProjectPath();
    const auto script = project.scriptText();
    require(project.closeProject() && project.openProject(path) && project.scriptText() == script, "reopen lost content");
    require(file.open(QIODevice::ReadOnly) && QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256) == hash, "original modified");
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName("SceneForgeTests"); QCoreApplication::setApplicationName("ImportStructureTests");
    try { verifyCandidates(); verifyWorkflow(); std::cout << "Structure suggestions, explicit selection, source retention and recovery passed.\n"; return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
