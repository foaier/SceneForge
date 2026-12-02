import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "RemovalBackupWorkflow"
    when: windowShown
    property var appWindow: null
    property string projectPath: ""
    Component {
        id: windowComponent
        ApplicationWindow {
            width: 900
            height: 620
            visible: true
            SceneForgeApp.ProjectRemovalDialog { projects: projectController }
        }
    }
    function init() {
        failOnWarning(/file:.*ProjectRemovalDialog.qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/removal-ui-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("移除前备份界面", ""))
        projectPath = projectController.currentProjectPath
        verify(projectController.closeProject())
        verify(projectController.previewProjectRemoval(projectPath))
        appWindow = windowComponent.createObject(null)
        appWindow.requestActivate()
        tryCompare(appWindow, "active", true)
        var dialog = findChild(appWindow, "removeProjectDialog")
        dialog.open()
        tryCompare(dialog, "opened", true)
    }
    function cleanup() {
        projectController.cancelProjectRemoval()
        tryCompare(projectController, "projectRemovalBusy", false, 10000)
        tryCompare(projectController, "removalPreviewBusy", false, 10000)
        tryCompare(projectController, "removalBackupBusy", false, 10000)
        appWindow.destroy()
        appWindow = null
    }
    function test_cancelRetryAndSeparateRemovalConfirmation() {
        var dialog = findChild(appWindow, "removeProjectDialog")
        var ack = findChild(dialog, "removalAcknowledgement")
        var confirm = findChild(dialog, "confirmProjectRemoval")
        verify(!confirm.enabled)
        dialog.startBackup("file:///" + documentExportDirectory.replace(/\\/g, "/"))
        verify(dialog.running && !confirm.enabled && findChild(dialog, "removalBackupProgress").visible)
        keyClick(Qt.Key_Escape)
        tryCompare(projectController, "removalBackupBusy", false, 10000)
        compare(projectController.removalBackupStatus.state, "cancelled")
        verify(dialog.visible && !confirm.enabled && !ack.checked)
        compare(projectController.projects.length, 1)
        findChild(dialog, "recheckRemovalRange").clicked()
        tryCompare(projectController, "removalPreviewBusy", false, 10000)
        verify(!!dialog.preview.id)
        dialog.startBackup("file:///" + documentExportDirectory.replace(/\\/g, "/"))
        tryCompare(projectController, "removalBackupBusy", false, 10000)
        compare(projectController.removalBackupStatus.state, "completed")
        verify(dialog.visible && !!dialog.preview.backupPath && !confirm.enabled && !ack.checked)
        compare(projectController.projects.length, 1)
        for (var i = 0; i < 15 && !ack.activeFocus; ++i) keyClick(Qt.Key_Tab)
        verify(ack.activeFocus)
        keyClick(Qt.Key_Space)
        verify(confirm.enabled)
        grabImage(appWindow.contentItem).save(documentImportScreenshotPath + ".removal-backup.png")
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
        compare(projectController.projects.length, 1)
        compare(Object.keys(projectController.projectRemovalPreview).length, 0)
    }
    function test_failedDestinationAndFolderCancel() {
        var dialog = findChild(appWindow, "removeProjectDialog")
        var folder = findChild(dialog, "removalBackupFolder")
        folder.options = FolderDialog.DontUseNativeDialog
        folder.currentFolder = "file:///" + documentExportDirectory.replace(/\\/g, "/")
        var backup = findChild(dialog, "backupBeforeRemoval")
        for (var i = 0; i < 15 && !backup.activeFocus; ++i) keyClick(Qt.Key_Tab)
        verify(backup.activeFocus)
        keyClick(Qt.Key_Space)
        tryCompare(folder, "visible", true)
        keyClick(Qt.Key_Escape)
        tryCompare(folder, "visible", false)
        tryCompare(findChild(dialog, "backupBeforeRemoval"), "activeFocus", true)
        dialog.startBackup("file:///" + projectPath.replace(/\\/g, "/"))
        verify(!dialog.running && projectController.errorMessage.length > 0)
        verify(!findChild(dialog, "confirmProjectRemoval").enabled && dialog.visible)
        findChild(dialog, "recheckRemovalRange").clicked()
        tryCompare(projectController, "removalPreviewBusy", false, 10000)
        verify(!!dialog.preview.id)
        verify(!findChild(dialog, "removalAcknowledgement").checked)
        compare(projectController.projects.length, 1)
    }
    function test_closeDuringBackupDiscardsRemovalContext() {
        var dialog = findChild(appWindow, "removeProjectDialog")
        dialog.startBackup("file:///" + documentExportDirectory.replace(/\\/g, "/"))
        verify(dialog.running)
        dialog.close()
        tryCompare(dialog, "visible", false)
        tryCompare(projectController, "removalBackupBusy", false, 10000)
        compare(projectController.removalBackupStatus.state, "cancelled")
        compare(Object.keys(projectController.projectRemovalPreview).length, 0)
        verify(!projectController.confirmProjectRemoval())
        compare(projectController.projects.length, 1)
    }
    function test_inspectionCancellationRetryAndAcknowledgement() {
        var dialog = findChild(appWindow, "removeProjectDialog")
        var ack = findChild(dialog, "removalAcknowledgement")
        var confirm = findChild(dialog, "confirmProjectRemoval")
        ack.checked = true
        verify(confirm.enabled)
        dialog.recheck()
        verify(dialog.inspecting && !ack.checked && !confirm.enabled)
        verify(!findChild(dialog, "backupBeforeRemoval").visible)
        verify(findChild(dialog, "removalBackupProgress").visible)
        keyClick(Qt.Key_Escape)
        tryCompare(projectController, "removalPreviewBusy", false, 10000)
        compare(projectController.removalPreviewStatus.state, "cancelled")
        verify(dialog.opened && !confirm.enabled && !ack.enabled)
        verify(findChild(dialog, "recheckRemovalRange").enabled)
        for (var i = 0; i < 15 && !findChild(dialog, "recheckRemovalRange").activeFocus; ++i) keyClick(Qt.Key_Tab)
        verify(findChild(dialog, "recheckRemovalRange").activeFocus)
        keyClick(Qt.Key_Space)
        tryCompare(projectController, "removalPreviewBusy", false, 10000)
        compare(projectController.removalPreviewStatus.state, "completed")
        verify(!!dialog.preview.id && ack.enabled && !ack.checked && !confirm.enabled)
        compare(projectController.projects.length, 1)
        grabImage(appWindow.contentItem).save(documentImportScreenshotPath + ".removal-preview.png")
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
        compare(Object.keys(projectController.projectRemovalPreview).length, 0)
    }
    function test_closeDuringInitialInspectionDiscardsResult() {
        var dialog = findChild(appWindow, "removeProjectDialog")
        dialog.close()
        tryCompare(dialog, "visible", false)
        dialog.showProject(projectPath)
        verify(projectController.removalPreviewBusy && !dialog.preview.id)
        dialog.close()
        tryCompare(projectController, "removalPreviewBusy", false, 10000)
        compare(projectController.removalPreviewStatus.state, "cancelled")
        compare(Object.keys(projectController.projectRemovalPreview).length, 0)
        verify(!projectController.confirmProjectRemoval())
        dialog.showProject(projectPath)
        tryCompare(dialog, "opened", true)
        tryCompare(projectController, "removalPreviewBusy", false, 10000)
        verify(!!dialog.preview.id && !findChild(dialog, "confirmProjectRemoval").enabled)
        compare(projectController.projects.length, 1)
    }
}
