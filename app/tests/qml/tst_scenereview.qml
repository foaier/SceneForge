import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "SceneReviewWorkflow"
    when: windowShown
    property var appWindow: null
    property string sceneId: ""
    property string blockId: ""
    property string episodeId: ""
    property string impactId: ""
    Component { id: mainComponent; SceneForgeApp.Main { visible: true; width: 900; height: 620 } }
    function findVisual(item, name) {
        if (item.objectName === name) return item
        if (!item.children) return null
        for (var i = 0; i < item.children.length; ++i) {
            var found = findVisual(item.children[i], name)
            if (found) return found
        }
        return null
    }
    function control(dialog, name) { return findChild(dialog, name) || findVisual(dialog.contentItem, name) }
    function activate(item) {
        verify(item !== null)
        item.forceActiveFocus(Qt.TabFocusReason)
        tryCompare(item, "activeFocus", true)
        keyClick(Qt.Key_Space)
    }
    function save() {
        projectController.retrySave()
        tryCompare(projectController, "saveStatus", "saved", 5000)
    }
    function impact() { return projectController.storyImpacts.find(item => item.id === impactId) }
    function init() {
        failOnWarning(/file:.*SceneReviewDialog.qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/scene-review-ui-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("场次复核验证", "", "series") && projectController.createScene())
        episodeId = projectController.currentEpisodeId
        sceneId = projectController.scenes[0].id
        blockId = projectController.scriptBlocks[0].id
        verify(projectController.setScriptBlockScene(blockId, sceneId))
        verify(projectController.updateScriptBlock(blockId, "action", "林岚走进旧钟楼 <二层>。"))
        verify(projectController.updateSceneBreakdown(projectController.sceneDetailsSnapshot(sceneId),
            {location: "旧钟楼 <二层>", timeOfDay: "深夜", actionSummary: "进入钟楼", emotionalGoal: "紧张"}))
        save()
        verify(projectController.updateScriptBlock(blockId, "dialogue", "林岚：我已经离开钟楼了。"))
        save()
        impactId = projectController.storyImpacts.find(item => item.targetType === "scene").id
        appWindow = mainComponent.createObject(null)
        verify(waitForRendering(appWindow.contentItem))
        // Windows 窗口显露与前一宿主关闭异步完成，限时请求前置后仍须验证真实激活。
        tryVerify(function() {
            if (!appWindow.active) { appWindow.raise(); appWindow.requestActivate() }
            return appWindow.active
        }, 5000, "场次复核测试窗口未能激活")
    }
    function cleanup() {
        if (appWindow) appWindow.destroy()
        appWindow = null
        save()
        verify(projectController.closeProject())
    }
    function scrollTo(item) {
        verify(item !== null)
        var viewport = findChild(appWindow, "projectPageScroll").contentItem
        var point = item.mapToItem(viewport.contentItem, 0, 0)
        viewport.contentY = Math.max(0, Math.min(viewport.contentHeight - viewport.height, point.y - 20))
    }
    function openDialog() {
        var button = findVisual(appWindow.contentItem, "reviewSceneChanges_" + sceneId)
        verify(button !== null && button.visible)
        scrollTo(button)
        activate(button)
        var dialog = findChild(appWindow, "sceneReviewDialog")
        tryCompare(dialog, "opened", true)
        tryCompare(control(dialog, "sceneReviewContent"), "activeFocus", true)
        return dialog
    }
    function test_evidenceKeyboardKeepAndReopen() {
        var beforeScene = JSON.stringify(projectController.scenes)
        var beforeBlocks = JSON.stringify(projectController.scriptBlocks)
        var dialog = openDialog()
        var content = control(dialog, "sceneReviewContent")
        verify(content.readOnly)
        compare(content.textFormat, TextEdit.PlainText)
        verify(content.text.indexOf("旧钟楼 <二层>") >= 0 && content.text.indexOf("我已经离开钟楼了") >= 0)
        var text = content.text
        keyClick(Qt.Key_X)
        compare(content.text, text)
        waitForRendering(appWindow.contentItem)
        grabImage(appWindow.contentItem).save(documentImportScreenshotPath + ".scene-review.png")
        keyClick(Qt.Key_Tab)
        tryCompare(control(dialog, "editReviewedScene"), "activeFocus", true)
        keyClick(Qt.Key_Backtab, Qt.ShiftModifier)
        tryCompare(content, "activeFocus", true)
        activate(control(dialog, "sceneReviewCurrentTab"))
        verify(content.text.indexOf("地点：旧钟楼 <二层>") >= 0 && content.text.indexOf("情绪目标：紧张") >= 0)
        activate(control(dialog, "sceneReviewScriptTab"))
        verify(content.text.indexOf("我已经离开钟楼了") >= 0)
        activate(control(dialog, "keepSceneValues"))
        tryCompare(dialog, "visible", false)
        compare(impact().reviewStatus, "reviewed")
        compare(JSON.stringify(projectController.scenes), beforeScene)
        compare(JSON.stringify(projectController.scriptBlocks), beforeBlocks)
        tryCompare(findVisual(appWindow.contentItem, "reviewSceneChanges_" + sceneId), "visible", false)
        var path = projectController.currentProjectPath
        verify(projectController.closeProject() && projectController.openProject(path))
        compare(impact().reviewStatus, "reviewed")
        verify(projectController.setStoryImpactReviewed(impactId, false))
        dialog = openDialog()
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
        compare(impact().reviewStatus, "open")
    }
    function test_cancelAndStaleScript() {
        var dialog = openDialog()
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
        compare(impact().reviewStatus, "open")
        dialog = openDialog()
        verify(projectController.updateScriptBlock(blockId, "dialogue", "新变化不能被旧窗口确认"))
        tryCompare(control(dialog, "keepSceneValues"), "enabled", false)
        dialog.keepValues()
        verify(dialog.visible && dialog.localError.indexOf("已变化") >= 0)
        save()
        dialog.keepValues()
        verify(dialog.visible && dialog.localError.indexOf("已变化") >= 0)
        compare(impact().reviewStatus, "open")
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
        dialog = openDialog()
        verify(control(dialog, "sceneReviewContent").text.indexOf("新变化不能被旧窗口确认") >= 0)
        activate(control(dialog, "keepSceneValues"))
        tryCompare(dialog, "visible", false)
        compare(impact().reviewStatus, "open")
        verify(findVisual(appWindow.contentItem, "reviewSceneChanges_" + sceneId).visible)
    }
    function test_editCurrentValuesThenReview() {
        var dialog = openDialog()
        activate(control(dialog, "editReviewedScene"))
        tryCompare(dialog, "visible", false)
        var editor = findChild(appWindow, "sceneDetailsDialog")
        tryCompare(editor, "opened", true)
        var location = control(editor, "sceneDetails_location")
        location.remove(0, location.length)
        location.insert(0, "钟楼外的小巷")
        editor.apply()
        tryCompare(editor, "visible", false)
        save()
        compare(impact().reviewStatus, "open")
        dialog = openDialog()
        activate(control(dialog, "sceneReviewCurrentTab"))
        verify(control(dialog, "sceneReviewContent").text.indexOf("钟楼外的小巷") >= 0)
        activate(control(dialog, "keepSceneValues"))
        tryCompare(dialog, "visible", false)
        compare(impact().reviewStatus, "reviewed")
    }
    function test_crossEpisodeAndDeletedTarget() {
        verify(projectController.createEpisode("第二集"))
        save()
        var button = findVisual(appWindow.contentItem, "storyImpactReviewedButton_" + impactId)
        scrollTo(button)
        activate(button)
        var dialog = findChild(appWindow, "sceneReviewDialog")
        tryCompare(dialog, "opened", true)
        compare(projectController.currentEpisodeId, episodeId)
        compare(dialog.context.scene.id, sceneId)
        verify(projectController.removeScene(sceneId))
        save()
        dialog.keepValues()
        verify(dialog.visible && dialog.localError.indexOf("已变化") >= 0)
        compare(impact().reviewStatus, "open")
        keyClick(Qt.Key_Escape)
    }
    function test_reviewStateChangedAndProjectClosed() {
        var dialog = openDialog()
        verify(projectController.setStoryImpactIntentional(impactId, true, "有意保留旧时间"))
        dialog.keepValues()
        verify(dialog.visible && dialog.localError.indexOf("已变化") >= 0)
        compare(impact().reviewStatus, "intentional")
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
        verify(projectController.setStoryImpactIntentional(impactId, false, ""))
        dialog = openDialog()
        verify(projectController.closeProject() && projectController.createProject("新作品", ""))
        dialog.keepValues()
        verify(dialog.visible && dialog.localError.indexOf("已变化") >= 0)
        compare(projectController.scenes.length, 0)
        keyClick(Qt.Key_Escape)
    }
}
