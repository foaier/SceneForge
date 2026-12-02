import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "ShotDesignWorkflow"
    when: windowShown
    property var appWindow: null
    property string shotId: ""
    Component {
        id: windowComponent
        ApplicationWindow {
            visible: true
            width: 900
            height: 620
            SceneForgeApp.ShotDesignDialog { projects: projectController }
        }
    }
    Component { id: mainComponent; SceneForgeApp.Main { visible: true; width: 900; height: 620 } }
    function snapshot() {
        return projectController.shots.find(function(shot) { return shot.id === shotId })
    }
    function init() {
        failOnWarning(/file:.*ShotDesignDialog.qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/shot-ui-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("手工分镜", ""))
        verify(projectController.createScene())
        verify(projectController.createShot(projectController.scenes[0].id))
        shotId = projectController.shots[0].id
        appWindow = windowComponent.createObject(null)
        appWindow.requestActivate()
        tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        appWindow.destroy()
        appWindow = null
        projectController.retrySave()
        tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }
    function openDialog() {
        var dialog = findChild(appWindow, "shotDesignDialog")
        dialog.showShot(snapshot())
        tryCompare(dialog, "opened", true)
        tryCompare(findChild(dialog, "shotDesignDescription"), "activeFocus", true)
        return dialog
    }
    function tabTo(item) {
        for (var i = 0; i < 35 && !item.activeFocus; ++i) keyClick(Qt.Key_Tab)
        verify(item.activeFocus, "未能通过 Tab 到达 " + item.objectName)
    }
    function test_keyboardEditSwitchAndApply() {
        var dialog = openDialog()
        var description = findChild(dialog, "shotDesignDescription")
        keyClick(Qt.Key_A)
        keyClick(Qt.Key_Return)
        keyClick(Qt.Key_B)
        compare(snapshot().description, "")
        var toggle = findChild(dialog, "shotProfessionalView")
        tabTo(toggle)
        keyClick(Qt.Key_Space)
        verify(dialog.professional)
        var duration = findChild(dialog, "shotDesignDuration")
        tabTo(duration)
        keyClick(Qt.Key_3)
        keyClick(Qt.Key_Period)
        keyClick(Qt.Key_5)
        var subject = findVisual(dialog.contentItem, "shotDesign_subject")
        tabTo(subject)
        keyClick(Qt.Key_C)
        var sound = findVisual(dialog.contentItem, "shotDesign_soundNotes")
        tabTo(sound)
        keyClick(Qt.Key_D)
        var viewport = sound.mapToItem(appWindow.contentItem, 0, 0)
        verify(viewport.y >= 0 && viewport.y + sound.height < appWindow.height)
        grabImage(appWindow.contentItem).save(documentImportScreenshotPath + ".shot-design.png")
        tabTo(toggle)
        keyClick(Qt.Key_Space)
        verify(!dialog.professional)
        compare(description.text.toLowerCase(), "a\nb")
        tabTo(toggle)
        keyClick(Qt.Key_Space)
        compare(subject.text.toLowerCase(), "c")
        compare(sound.text.toLowerCase(), "d")
        var apply = findChild(dialog, "applyShotDesign")
        tabTo(apply)
        keyClick(Qt.Key_Space)
        verify(dialog.localError === "", dialog.localError)
        tryCompare(dialog, "visible", false)
        compare(snapshot().description.toLowerCase(), "a\nb")
        compare(snapshot().design.durationSeconds, 3.5)
        compare(snapshot().design.subject.toLowerCase(), "c")
        compare(snapshot().design.soundNotes.toLowerCase(), "d")
        projectController.retrySave()
        tryCompare(projectController, "saveStatus", "saved", 5000)
        var path = projectController.currentProjectPath
        verify(projectController.closeProject() && projectController.openProject(path))
        compare(snapshot().design.durationSeconds, 3.5)
        compare(snapshot().design.soundNotes.toLowerCase(), "d")
    }
    function test_cancelAndInvalidDurationPreserveShot() {
        var baseline = JSON.stringify(snapshot())
        var dialog = openDialog()
        findChild(dialog, "shotDesignDescription").text = "未采用画面"
        findChild(dialog, "shotDesignDuration").text = "-5"
        dialog.apply()
        verify(dialog.visible && dialog.localError.length > 0)
        compare(JSON.stringify(snapshot()), baseline)
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
        compare(JSON.stringify(snapshot()), baseline)
    }
    function test_staleEditCannotOverwrite() {
        var dialog = openDialog()
        findChild(dialog, "shotDesignDescription").text = "窗口内草案"
        verify(projectController.updateShot(shotId, "外部更改", "更新后的画面"))
        dialog.apply()
        verify(dialog.visible && dialog.localError.indexOf("已变化") >= 0)
        compare(snapshot().description, "更新后的画面")
        dialog.close()
        tryCompare(dialog, "visible", false)
        dialog = openDialog()
        compare(findChild(dialog, "shotDesignDescription").text, "更新后的画面")
    }
    function findVisual(item, name) {
        if (item.objectName === name) return item
        if (!item.children) return null
        for (var i = 0; i < item.children.length; ++i) {
            var found = findVisual(item.children[i], name)
            if (found) return found
        }
        return null
    }
    function test_mainEntryAndStableOrdering() {
        verify(projectController.createShot(projectController.scenes[0].id))
        verify(projectController.createVisualReference(projectController.scenes[0].id))
        var reference = projectController.visualReferences[0].id
        verify(projectController.setVisualReferenceShot(reference, shotId, true))
        appWindow.destroy()
        appWindow = mainComponent.createObject(null)
        appWindow.requestActivate()
        tryCompare(appWindow, "active", true)
        var repeater = findChild(appWindow, "shotsRepeater")
        tryCompare(repeater, "count", 2)
        var firstCard = repeater.itemAt(0)
        verify(!findVisual(firstCard, "moveShotUp_" + shotId).enabled)
        findVisual(firstCard, "editShotDesign_" + shotId).clicked()
        var dialog = findChild(appWindow, "shotDesignDialog")
        tryCompare(dialog, "opened", true)
        dialog.close()
        tryCompare(dialog, "visible", false)
        findVisual(repeater.itemAt(0), "moveShotDown_" + shotId).clicked()
        compare(projectController.shots[1].id, shotId)
        compare(projectController.visualReferences[0].shotIds[0], shotId)
    }
}
