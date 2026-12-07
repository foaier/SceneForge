import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as App

TestCase {
    name: "SceneExtractionWorkflow"
    when: windowShown
    property var host: null
    property string block: ""
    Component { id: windowComponent; App.Main { visible: true; width: 900; height: 620 } }
    function init() {
        failOnWarning(/file:.*(SceneExtractionDialog|SceneDetailsDialog).qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/extract-" + Date.now()))
        verify(projectController.createProject("抽取验证", ""))
        block = projectController.scriptBlocks[0].id
        verify(projectController.updateScriptBlock(block, "scene_heading", "INT. CLOCK TOWER - NIGHT"))
        host = windowComponent.createObject(null)
        host.requestActivate(); tryCompare(host, "active", true)
    }
    function cleanup() {
        if (host) host.destroy()
        host = null
        projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }
    function activate(item) { verify(item); item.forceActiveFocus(); tryCompare(item, "activeFocus", true); keyClick(Qt.Key_Space) }
    function visual(item, name) {
        if (item.objectName === name) return item
        for (let child of (item.children || [])) {
            let found = visual(child, name)
            if (found) return found
        }
        return null
    }
    function createScene() {
        let dialog = findChild(host, "sceneExtractionDialog")
        dialog.showPreview(); tryCompare(dialog, "opened", true)
        // 用户阅读候选时自动保存可以完成；内容未改变，确认依据应继续有效。
        tryCompare(projectController, "saveStatus", "saved", 5000)
        compare(projectController.unassignedSceneExtractionPreview().baseline.revision,
                dialog.preview.baseline.revision, "仅完成保存不能使未修改的候选过期")
        compare(projectController.scenes.length, 0)
        compare(findChild(dialog, "applySceneExtraction").enabled, false)
        activate(findChild(dialog, "sceneExtractionConfirmed"))
        activate(findChild(dialog, "applySceneExtraction"))
        tryCompare(dialog, "opened", false)
        compare(projectController.scenes.length, 1)
        compare(projectController.scenes[0].contentStatus, "suggestion")
        return projectController.scenes[0].id
    }
    function test_partialAdoptionAndCancel() {
        let scene = createScene()
        verify(projectController.updateScriptBlock(block, "scene_heading", "EXT. STREET - DAY"))
        let dialog = findChild(host, "sceneDetailsDialog")
        dialog.showScene(scene); tryCompare(dialog, "opened", true)
        activate(findChild(dialog, "sceneExtractionTab"))
        activate(findChild(dialog, "extractSceneFields"))
        compare(dialog.extraction.values.location, "STREET")
        activate(visual(dialog.contentItem, "adoptSceneField_location"))
        compare(dialog.edited.location, "STREET")
        compare(projectController.scenes[0].breakdown.location, "CLOCK TOWER")
        grabImage(host.contentItem).save(documentImportScreenshotPath + ".scene-extraction.png")
        keyClick(Qt.Key_Escape); tryCompare(dialog, "opened", false)
        compare(projectController.scenes[0].breakdown.location, "CLOCK TOWER")
        dialog.showScene(scene); tryCompare(dialog, "opened", true)
        activate(findChild(dialog, "sceneExtractionTab"))
        activate(findChild(dialog, "extractSceneFields"))
        activate(visual(dialog.contentItem, "adoptSceneField_location"))
        dialog.apply()
        tryCompare(dialog, "opened", false)
        compare(projectController.scenes[0].breakdown.location, "STREET")
        compare(projectController.scenes[0].breakdown.timeOfDay, "NIGHT")
    }
    function test_staleAndCancel() {
        let dialog = findChild(host, "sceneExtractionDialog")
        dialog.showPreview(); tryCompare(dialog, "opened", true)
        keyClick(Qt.Key_Escape); tryCompare(dialog, "opened", false)
        compare(projectController.scenes.length, 0)
        dialog.showPreview(); tryCompare(dialog, "opened", true)
        verify(projectController.updateScriptBlock(block, "scene_heading", "EXT. STREET - DAY"))
        activate(findChild(dialog, "sceneExtractionConfirmed"))
        activate(findChild(dialog, "applySceneExtraction"))
        verify(dialog.opened && projectController.errorMessage.length > 0)
        compare(projectController.scenes.length, 0)
        dialog.close()
    }
}
