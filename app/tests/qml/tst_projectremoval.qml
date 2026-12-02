import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "ProjectRemovalWorkflow"
    when: windowShown
    property var appWindow: null
    property string source: ""
    Component {
        id: windowComponent
        ApplicationWindow {
            visible: true
            width: 900
            height: 620
            SceneForgeApp.ProjectRemovalDialog { projects: removalTestController }
        }
    }
    function init() {
        failOnWarning(/file:.*ProjectRemovalDialog.qml/)
        removalTestBackend.reset(false)
        verify(removalTestController.setLibraryRoot(documentExportDirectory + "/remove-ui-" + Date.now() + "-" + Math.random()))
        verify(removalTestController.createProject("后台移除界面", ""))
        source = removalTestController.currentProjectPath
        verify(removalTestController.closeProject() && removalTestController.previewProjectRemoval(source))
        appWindow = windowComponent.createObject(null)
        appWindow.requestActivate()
        tryCompare(appWindow, "active", true)
        var dialog = findChild(appWindow, "removeProjectDialog")
        dialog.open()
        tryCompare(dialog, "opened", true)
    }
    function cleanup() {
        removalTestController.cancelProjectRemoval()
        if (removalTestController.projectRemovalBusy) removalTestBackend.finish()
        tryCompare(removalTestController, "projectRemovalBusy", false, 10000)
        tryCompare(removalTestController, "removalPreviewBusy", false, 10000)
        appWindow.destroy()
        appWindow = null
    }
    function test_keyboardCancelRequiresFreshConfirmation() {
        var dialog = findChild(appWindow, "removeProjectDialog")
        var ack = findChild(dialog, "removalAcknowledgement")
        var confirm = findChild(dialog, "confirmProjectRemoval")
        verify(!confirm.enabled)
        for (var i = 0; i < 15 && !ack.activeFocus; ++i) keyClick(Qt.Key_Tab)
        verify(ack.activeFocus)
        keyClick(Qt.Key_Space)
        for (var j = 0; j < 15 && !confirm.activeFocus; ++j) keyClick(Qt.Key_Tab)
        verify(confirm.activeFocus)
        keyClick(Qt.Key_Space)
        verify(dialog.removing && !confirm.enabled && !ack.checked)
        keyClick(Qt.Key_Escape)
        tryCompare(removalTestController, "projectRemovalBusy", false, 10000)
        compare(removalTestController.projectRemovalStatus.state, "cancelled")
        verify(!removalTestBackend.entered() && dialog.visible && !confirm.enabled)
        verify(!removalTestController.startProjectRemoval())
        dialog.recheck()
        tryCompare(removalTestController, "removalPreviewBusy", false, 10000)
        verify(!!dialog.preview.id && !ack.checked && !confirm.enabled)
        compare(removalTestController.projects.length, 1)
    }
    function test_systemBoundaryFailureAndRetry() {
        var dialog = findChild(appWindow, "removeProjectDialog")
        var confirm = findChild(dialog, "confirmProjectRemoval")
        removalTestBackend.reset(true)
        findChild(dialog, "removalAcknowledgement").checked = true
        confirm.clicked()
        tryVerify(function() { return removalTestBackend.entered() })
        // 后台原子状态先变化，界面随后收到排队通知；分别等待两者到达系统边界。
        tryVerify(function() { return dialog.removing && !removalTestController.projectRemovalStatus.canCancel })
        tryCompare(findChild(dialog, "cancelRemovalBackup"), "enabled", false)
        keyClick(Qt.Key_Escape)
        verify(dialog.visible && dialog.removing)
        grabImage(appWindow.contentItem).save(documentImportScreenshotPath + ".removal-system.png")
        removalTestBackend.finish()
        tryCompare(removalTestController, "projectRemovalBusy", false, 10000)
        compare(removalTestController.projectRemovalStatus.state, "failed")
        verify(dialog.visible && !confirm.enabled && !dialog.preview.id)
        verify(removalTestController.errorMessage.indexOf("核对原位置与回收站") >= 0)
        compare(removalTestController.projects.length, 1)
        dialog.recheck()
        tryCompare(removalTestController, "removalPreviewBusy", false, 10000)
        verify(!!dialog.preview.id && !confirm.enabled)
        removalTestBackend.reset(false)
        findChild(dialog, "removalAcknowledgement").checked = true
        confirm.clicked()
        tryVerify(function() { return removalTestBackend.entered() })
        removalTestBackend.finish()
        tryCompare(dialog, "visible", false, 10000)
        compare(removalTestController.projectRemovalStatus.state, "completed")
        compare(removalTestController.projects.length, 0)
    }
    function test_dialogCloseAfterSystemEntryUsesActualResult() {
        var dialog = findChild(appWindow, "removeProjectDialog")
        findChild(dialog, "removalAcknowledgement").checked = true
        findChild(dialog, "confirmProjectRemoval").clicked()
        tryVerify(function() { return removalTestBackend.entered() })
        dialog.close()
        verify(removalTestController.projectRemovalBusy)
        removalTestBackend.finish()
        tryCompare(removalTestController, "projectRemovalBusy", false, 10000)
        verify(!dialog.visible)
        compare(removalTestController.projectRemovalStatus.state, "completed")
        compare(removalTestController.projects.length, 0)
        compare(Object.keys(removalTestController.projectRemovalPreview).length, 0)
    }
}
