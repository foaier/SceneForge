import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as App

TestCase {
    name: "StoryStructureWorkflow"
    when: windowShown
    property var host: null
    Component { id: windowComponent; App.Main { visible: true; width: 900; height: 620 } }
    function init() {
        failOnWarning(/file:.*StoryStructureDialog.qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/structure-" + Date.now()))
        verify(projectController.createProject("拆合测试", "", "series"))
        verify(projectController.createScene())
        let scene = projectController.scenes[0].id
        let block = projectController.scriptBlocks[0].id
        verify(projectController.setScriptBlockScene(block, scene))
        verify(projectController.updateScriptBlock(block, "action", "第一段第二段"))
        verify(projectController.splitScriptBlock(block, 3))
        projectController.retrySave()
        tryCompare(projectController, "saveStatus", "saved", 5000)
        host = windowComponent.createObject(null)
        host.requestActivate()
        tryCompare(host, "active", true)
    }
    function cleanup() {
        if (host) host.destroy()
        host = null
        projectController.retrySave()
        tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }
    function activate(item) { verify(item); item.forceActiveFocus(); tryCompare(item, "activeFocus", true); keyClick(Qt.Key_Space) }
    function test_previewAndConfirm() {
        let dialog = findChild(host, "storyStructureDialog")
        dialog.showOperation("split_scene", projectController.scenes[0].id)
        tryCompare(dialog, "opened", true)
        compare(findChild(dialog, "structureApply").enabled, false)
        activate(findChild(dialog, "structurePreview"))
        compare(projectController.scenes.length, 1)
        verify(dialog.preview.summary.length > 0)
        activate(findChild(dialog, "structureConfirmed"))
        activate(findChild(dialog, "structureApply"))
        tryCompare(dialog, "opened", false)
        compare(projectController.scenes.length, 2)
        dialog.showOperation("merge_scene", projectController.scenes[0].id)
        tryCompare(dialog, "opened", true)
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "opened", false)
        compare(projectController.scenes.length, 2)
    }
    function test_stalePreview() {
        let dialog = findChild(host, "storyStructureDialog")
        dialog.showOperation("split_scene", projectController.scenes[0].id)
        tryCompare(dialog, "opened", true)
        activate(findChild(dialog, "structurePreview"))
        verify(projectController.updateSceneTitle(projectController.scenes[0].id, "已变化"))
        activate(findChild(dialog, "structureConfirmed"))
        activate(findChild(dialog, "structureApply"))
        compare(projectController.scenes.length, 1)
        verify(dialog.opened)
        verify(projectController.errorMessage.length > 0)
        dialog.close()
    }
    function test_shotSplit() {
        verify(projectController.createShot(projectController.scenes[0].id))
        let shot = projectController.shots[0]
        let shotId = shot.id
        verify(projectController.updateShotDesign(projectController.currentProjectId, projectController.currentEpisodeId, shot, "", {durationSeconds: 10}))
        let dialog = findChild(host, "storyStructureDialog")
        dialog.showOperation("split_shot", shotId); tryCompare(dialog, "opened", true)
        let duration = findChild(dialog, "structureSplitDuration")
        duration.forceActiveFocus(); keyClick(Qt.Key_4)
        activate(findChild(dialog, "structurePreview"))
        compare(projectController.shots.length, 1)
        activate(findChild(dialog, "structureConfirmed"))
        activate(findChild(dialog, "structureApply"))
        tryCompare(dialog, "opened", false)
        compare(projectController.shots.length, 2)
        compare(projectController.shots[0].design.durationSeconds, 4)
        compare(projectController.shots[1].design.durationSeconds, 6)
    }
}
