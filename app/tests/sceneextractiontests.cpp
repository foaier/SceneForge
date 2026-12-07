#include "../src/project/projectcontroller.h"
#include "../src/project/sceneextraction.h"
#include <QCoreApplication>
#include <QEventLoop>
#include <QTemporaryDir>
#include <QTimer>
#include <iostream>
#include <stdexcept>

using namespace sceneforge::project;
namespace {
void require(bool result, const QString& error) { if (!result) throw std::runtime_error(error.toStdString()); }
void save(ProjectController& c) {
    c.retrySave(); QEventLoop loop;
    QObject::connect(&c, &ProjectController::saveStatusChanged, &loop, [&] { if (c.saveStatus() == "saved" || c.saveStatus() == "failed") loop.quit(); });
    QTimer::singleShot(5000, &loop, &QEventLoop::quit); loop.exec();
    require(c.saveStatus() == "saved", c.errorMessage());
}
void verify()
{
    QTemporaryDir temp;
    ProjectController c;
    require(c.setLibraryRoot(temp.path()) && c.createProject(QStringLiteral("抽取"), {}, "series"), c.errorMessage());
    const auto heading = c.scriptBlocks().first().toMap().value("id").toString();
    require(c.updateScriptBlock(heading, "scene_heading", "INT. CLOCK TOWER - NIGHT")
        && c.createScriptBlock("character", {}), c.errorMessage());
    const auto character = c.scriptBlocks().last().toMap().value("id").toString();
    require(c.updateScriptBlock(character, "character", QStringLiteral("林岚")) && c.createScriptBlock("action", {}), c.errorMessage());
    const auto action = c.scriptBlocks().last().toMap().value("id").toString();
    require(c.updateScriptBlock(action, "action", QStringLiteral("林岚拿起怀表。"))
        && c.createBibleItem("prop", QStringLiteral("怀表"), QStringLiteral("旧怀表")), c.errorMessage());
    auto preview = c.unassignedSceneExtractionPreview();
    save(c);
    require(c.unassignedSceneExtractionPreview() == preview, QStringLiteral("仅保存使未改变的场次候选过期"));
    require(preview.value("groups").toList().size() == 1 && c.scenes().isEmpty(), QStringLiteral("预览改变场次或分组错误"));
    require(c.applyUnassignedSceneExtraction(preview, {QStringLiteral("钟楼深夜")}), c.errorMessage());
    const auto scene = c.scenes().first().toMap();
    require(scene.value("contentStatus") == "suggestion" && scene.value("bibleItemIds").toStringList().isEmpty(), QStringLiteral("自动确认或创建设定关系"));
    const auto values = scene.value("breakdown").toMap();
    require(values.value("location") == "CLOCK TOWER" && values.value("timeOfDay") == "NIGHT"
        && values.value("characters") == QStringLiteral("林岚") && values.value("props") == QStringLiteral("怀表")
        && values.value("emotionalGoal").toString().isEmpty(), QStringLiteral("抽取字段错误"));
    require(!c.applyUnassignedSceneExtraction(preview, {QStringLiteral("重复")}), QStringLiteral("重复应用旧抽取"));
    const auto id = scene.value("id").toString();
    auto baseline = c.sceneDetailsSnapshot(id);
    const auto suggestion = c.sceneExtractionSuggestions(baseline);
    require(suggestion.value("values").toMap() == values && suggestion.value("evidence").toString().contains(action), QStringLiteral("来源或重提取错误"));
    require(c.updateScriptBlock(heading, "scene_heading", "EXT. STREET - DAY"), c.errorMessage());
    require(c.sceneExtractionSuggestions(baseline).isEmpty(), QStringLiteral("旧依据可重新抽取"));
    baseline = c.sceneDetailsSnapshot(id);
    const auto changed = c.sceneExtractionSuggestions(baseline).value("values").toMap();
    require(changed.value("setting") == "exterior" && c.scenes().first().toMap().value("breakdown") == values, QStringLiteral("候选自动覆盖"));
    require(c.updateSceneBreakdown(baseline, changed), c.errorMessage());
    save(c);
    const auto path = c.currentProjectPath();
    require(c.closeProject() && c.openProject(path), c.errorMessage());
    require(c.scenes().first().toMap().value("breakdown").toMap() == changed, QStringLiteral("重新抽取应用未持久化"));
    require(c.closeProject(), c.errorMessage());
    ScriptBlockDraft ambiguous; ambiguous.blockType = "scene_heading"; ambiguous.text = QStringLiteral("钟楼：也许夜晚");
    const auto uncertain = suggestSceneBreakdown({ambiguous}, {});
    require(uncertain.value("values").toMap().value("location").toString().isEmpty()
        && uncertain.value("warnings").toStringList().size() == 3, QStringLiteral("未知标题被确定解释"));
}
void revisionGuards()
{
    QTemporaryDir temp; ProjectController c;
    require(c.setLibraryRoot(temp.path()) && c.createProject(QStringLiteral("修订保护"), {}), c.errorMessage());
    const auto block = c.scriptBlocks().first().toMap().value("id").toString();
    require(c.updateScriptBlock(block, "scene_heading", "INT. TOWER - NIGHT"), c.errorMessage());
    auto preview = c.unassignedSceneExtractionPreview();
    require(c.updateScriptBlock(block, "scene_heading", "EXT. STREET - DAY")
        && c.updateScriptBlock(block, "scene_heading", "INT. TOWER - NIGHT"), c.errorMessage());
    save(c);
    require(!c.applyUnassignedSceneExtraction(preview, {"Tower"}) && c.scenes().isEmpty(), QStringLiteral("正文改回原值后错误复用旧预览"));
    preview = c.unassignedSceneExtractionPreview();
    require(c.renameProject(QStringLiteral("改名")) && c.renameProject(QStringLiteral("修订保护")), c.errorMessage());
    require(!c.applyUnassignedSceneExtraction(preview, {"Tower"}) && c.scenes().isEmpty(), QStringLiteral("改名再恢复后错误复用旧预览"));
    preview = c.unassignedSceneExtractionPreview(); const auto path = c.currentProjectPath();
    require(c.closeProject() && c.openProject(path), c.errorMessage());
    require(!c.applyUnassignedSceneExtraction(preview, {"Tower"}) && c.scenes().isEmpty(), QStringLiteral("重开同一作品后错误复用旧预览"));
    require(c.applyUnassignedSceneExtraction(c.unassignedSceneExtractionPreview(), {"Tower"}) && c.closeProject(), c.errorMessage());
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName("SceneForgeTests"); QCoreApplication::setApplicationName("SceneExtractionTests");
    try { verify(); revisionGuards(); std::cout << "Scene extraction, save-only stability, content/rename/reopen guards and re-extraction checks passed.\n"; return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
