import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "QualityIntentionalWorkflow"
    when: windowShown
    property var appWindow: null
    property string shotId: ""
    Component { id: mainComponent; SceneForgeApp.Main { visible: true; width: 900; height: 620 } }
    function findVisual(item, name) {
        if (item.objectName === name) return item
        if (!item.children) return null
        for (var i = 0; i < item.children.length; ++i) {
            var result = findVisual(item.children[i], name)
            if (result) return result
        }
        return null
    }
    function activate(item) {
        verify(item !== null)
        var viewport = findChild(appWindow, "projectPageScroll").contentItem
        var point = item.mapToItem(viewport.contentItem, 0, 0)
        viewport.contentY = Math.max(0, Math.min(viewport.contentHeight - viewport.height, point.y - 20))
        item.forceActiveFocus(Qt.TabFocusReason)
        tryCompare(item, "activeFocus", true)
        keyClick(Qt.Key_Space)
    }
    function finding() {
        return projectController.qualityReport.findings.find(item => item.code === "shot_action_missing")
    }
    function openDialog() {
        var id = finding().id
        activate(findVisual(appWindow.contentItem, "intentionalQuality_" + id))
        var dialog = findChild(appWindow, "qualityIntentionalDialog")
        tryCompare(dialog, "opened", true)
        tryCompare(findChild(dialog, "qualityIntentionalReason"), "activeFocus", true)
        return dialog
    }
    function init() {
        failOnWarning(/file:.*QualityIntentionalDialog.qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/quality-review-ui-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("有意变化复核", ""))
        verify(projectController.createScene())
        verify(projectController.createShot(projectController.scenes[0].id))
        shotId = projectController.shots[0].id
        verify(projectController.runStoryboardCheck(projectController.currentProjectId, "shot", shotId))
        appWindow = mainComponent.createObject(null)
        appWindow.requestActivate()
        tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        if (appWindow) appWindow.destroy()
        appWindow = null
        projectController.retrySave()
        tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }
    function test_keyboardSaveReopenAndRevoke() {
        var before = JSON.stringify(projectController.shots)
        var dialog = openDialog()
        keyClick(Qt.Key_A)
        keyClick(Qt.Key_Return)
        keyClick(Qt.Key_B)
        compare(finding().status, "")
        compare(finding().reviewReason, "")
        keyClick(Qt.Key_Tab)
        tryCompare(findChild(dialog, "saveQualityIntentional"), "activeFocus", true)
        compare(findChild(dialog, "qualityIntentionalReason").text.toLowerCase(), "a\nb")
        keyClick(Qt.Key_Backtab, Qt.ShiftModifier)
        tryCompare(findChild(dialog, "qualityIntentionalReason"), "activeFocus", true)
        keyClick(Qt.Key_Tab)
        tryCompare(findChild(dialog, "saveQualityIntentional"), "activeFocus", true)
        keyClick(Qt.Key_Space)
        tryCompare(dialog, "visible", false)
        compare(finding().status, "intentional")
        compare(finding().reviewReason.toLowerCase(), "a\nb")
        compare(projectController.qualityReport.scope.targetId, shotId)
        compare(JSON.stringify(projectController.shots), before)
        projectController.retrySave()
        tryCompare(projectController, "saveStatus", "saved", 5000)
        var path = projectController.currentProjectPath
        verify(projectController.closeProject() && projectController.openProject(path))
        projectController.runQualityCheck()
        compare(finding().status, "intentional")
        var id = finding().id
        var label = findVisual(appWindow.contentItem, "qualityReviewReason_" + id)
        verify(label.visible && label.text.toLowerCase().indexOf("a\nb") >= 0)
        activate(findVisual(appWindow.contentItem, "reopenQuality_" + id))
        compare(finding().status, "")
        compare(finding().reviewReason, "")
    }
    function test_cancelBlankAndEditReason() {
        var dialog = openDialog()
        var text = findChild(dialog, "qualityIntentionalReason")
        text.text = " \n　 "
        dialog.apply()
        verify(dialog.visible && dialog.localError.length > 0)
        compare(finding().status, "")
        text.text = "有意保留静止镜头，等待钟声。\n这是创作安排，不修改原画面。"
        compare(dialog.localError, "")
        grabImage(appWindow.contentItem).save(documentImportScreenshotPath + ".quality-intentional.png")
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
        compare(finding().status, "")
        dialog = openDialog()
        compare(findChild(dialog, "qualityIntentionalReason").text, "")
        findChild(dialog, "qualityIntentionalReason").text = "原理由"
        dialog.apply()
        tryCompare(dialog, "visible", false)
        dialog = openDialog()
        compare(findChild(dialog, "qualityIntentionalReason").text, "原理由")
        findChild(dialog, "qualityIntentionalReason").text = "新的理由"
        dialog.apply()
        tryCompare(dialog, "visible", false)
        compare(finding().reviewReason, "新的理由")
    }
    function test_staleDialogCannotOverwrite() {
        var dialog = openDialog()
        var id = finding().id
        findChild(dialog, "qualityIntentionalReason").text = "旧窗口的理由"
        verify(projectController.setQualityFindingStatus(id, "ignored"))
        dialog.apply()
        verify(dialog.visible && dialog.localError.indexOf("已变化") >= 0)
        compare(finding().status, "ignored")
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
        dialog = openDialog()
        findChild(dialog, "qualityIntentionalReason").text = "另一次旧理由"
        verify(projectController.updateShot(shotId, "镜头已更新", "新的画面依据"))
        dialog.apply()
        verify(dialog.visible && dialog.localError.indexOf("已变化") >= 0)
        compare(projectController.qualityReport.findings, undefined)
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
        verify(projectController.runStoryboardCheck(projectController.currentProjectId, "shot", shotId))
        compare(finding().status, "")
    }
    function test_projectSwitchCannotApplyOldReason() {
        var dialog = openDialog()
        findChild(dialog, "qualityIntentionalReason").text = "属于原作品的理由"
        projectController.retrySave()
        tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
        verify(projectController.createProject("新作品", ""))
        dialog.apply()
        verify(dialog.visible && dialog.localError.indexOf("已变化") >= 0)
        compare(projectController.qualityReport.findings, undefined)
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
    }
}
