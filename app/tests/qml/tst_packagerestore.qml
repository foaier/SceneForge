import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "ProjectPackageRestoreWorkflow"
    when: windowShown
    property var appWindow: null
    property string packagePath
    property string originalLibrary
    Component {
        id: windowComponent
        ApplicationWindow {
            width: 900
            height: 620
            visible: true
            SceneForgeApp.ProjectPackageRestoreDialog { projects: projectController }
        }
    }
    function fileUrl(path) { return "file:///" + path.replace(/\\/g, "/") }
    function init() {
        failOnWarning(/file:.*ProjectPackageRestoreDialog.qml/)
        originalLibrary = documentExportDirectory + "/restore-ui-" + Date.now() + "-" + Math.random()
        verify(projectController.setLibraryRoot(originalLibrary))
        verify(projectController.createProject("恢复预览验证", ""))
        verify(projectController.previewProjectPackage(fileUrl(documentExportDirectory), {media: false}))
        packagePath = projectController.projectPackagePreview.targetPath
        verify(projectController.confirmProjectPackage())
        verify(projectController.closeProject())
        appWindow = windowComponent.createObject(null)
        verify(appWindow !== null)
        appWindow.requestActivate()
        tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        projectController.cancelPackageRestorePreview()
        tryCompare(projectController, "packageRestorePreviewBusy", false, 10000)
        if (projectController.packageRestoreBusy) {
            projectController.cancelPackageRestore()
            tryCompare(projectController, "packageRestoreBusy", false, 10000)
        }
        projectController.cancelPackageRestorePreview()
        if (projectController.hasOpenProject) verify(projectController.closeProject())
        appWindow.destroy()
        appWindow = null
    }
    function openDialog() {
        var dialog = findChild(appWindow, "packageRestoreDialog")
        dialog.open()
        tryCompare(dialog, "opened", true)
        tryCompare(findChild(dialog, "chooseRestoreSource"), "activeFocus", true)
        dialog.sourceDirectory = fileUrl(packagePath)
        return dialog
    }
    function test_confirmationAndNameChange() {
        var dialog = openDialog()
        dialog.prepare()
        tryCompare(dialog, "hasPreview", true)
        var preview = findChild(dialog, "restorePreviewText")
        tryCompare(preview, "activeFocus", true)
        verify(preview.text.indexOf("未纳入：媒体文件") >= 0)
        verify(preview.text.indexOf(dialog.preview.targetPath) >= 0)
        var confirm = findChild(dialog, "confirmPackageRestore")
        var ack = findChild(dialog, "restoreAcknowledgement")
        verify(!confirm.enabled)
        compare(projectController.projects.length, 1)
        for (var i = 0; i < 20 && !ack.activeFocus; ++i) keyClick(Qt.Key_Tab)
        verify(ack.activeFocus)
        keyClick(Qt.Key_Space)
        verify(confirm.enabled)
        findChild(dialog, "editRestoreOptions").clicked()
        verify(!dialog.hasPreview && !ack.checked)
        var name = findChild(dialog, "restoreCopyName")
        tryCompare(name, "activeFocus", true)
        name.text = "命名后的恢复副本"
        dialog.prepare()
        tryCompare(dialog, "hasPreview", true)
        verify(preview.text.indexOf("命名后的恢复副本") >= 0 && !confirm.enabled)
        var target = dialog.preview.targetPath
        grabImage(appWindow.contentItem).save(documentImportScreenshotPath + ".package-restore.png")
        var point = confirm.mapToItem(appWindow.contentItem, 0, 0)
        verify(point.x >= 0 && point.y >= 0 && point.x + confirm.width <= appWindow.width
            && point.y + confirm.height <= appWindow.height)
        for (var j = 0; j < 20 && !ack.activeFocus; ++j) keyClick(Qt.Key_Tab)
        verify(ack.activeFocus)
        keyClick(Qt.Key_Space)
        for (var k = 0; k < 20 && !confirm.activeFocus; ++k) keyClick(Qt.Key_Tab)
        verify(confirm.activeFocus)
        keyClick(Qt.Key_Space)
        tryCompare(dialog, "visible", false)
        compare(projectController.projects.length, 2)
        verify(projectController.operationMessage.indexOf(target) >= 0)
    }
    function test_cancelAndChangedDestination() {
        var dialog = openDialog()
        dialog.prepare()
        tryCompare(dialog, "hasPreview", true)
        findChild(dialog, "restoreAcknowledgement").checked = true
        dialog.destination = fileUrl(packagePath)
        verify(!dialog.hasPreview && !findChild(dialog, "restoreAcknowledgement").checked)
        dialog.prepare()
        verify(!dialog.hasPreview && projectController.errorMessage.length > 0 && dialog.visible)
        compare(projectController.libraryRoot, originalLibrary)
        dialog.destination = fileUrl(documentExportDirectory)
        dialog.prepare()
        tryCompare(dialog, "hasPreview", true)
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
        compare(Object.keys(projectController.packageRestorePreview).length, 0)
        compare(projectController.projects.length, 1)
        compare(projectController.libraryRoot, originalLibrary)
    }
    function test_folderReturnAndInvalidPackage() {
        var dialog = openDialog()
        var chooser = findChild(dialog, "restoreSourceFolderDialog")
        chooser.options = FolderDialog.DontUseNativeDialog
        chooser.currentFolder = fileUrl(documentExportDirectory)
        keyClick(Qt.Key_Space)
        tryCompare(chooser, "visible", true)
        keyClick(Qt.Key_Escape)
        tryCompare(chooser, "visible", false)
        tryCompare(findChild(dialog, "chooseRestoreSource"), "activeFocus", true)
        verify(!dialog.hasPreview)
        compare(dialog.sourceDirectory.toString(), fileUrl(packagePath))
        dialog.sourceDirectory = fileUrl(documentExportDirectory)
        dialog.prepare()
        tryCompare(projectController, "packageRestorePreviewBusy", false, 10000)
        verify(!dialog.hasPreview && dialog.visible && projectController.errorMessage.length > 0)
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
        compare(projectController.projects.length, 1)
    }
    function test_backgroundCancelAndRetry() {
        var dialog = openDialog()
        dialog.prepare()
        tryCompare(dialog, "hasPreview", true)
        findChild(dialog, "restoreAcknowledgement").checked = true
        findChild(dialog, "confirmPackageRestore").clicked()
        verify(dialog.running && dialog.visible)
        verify(findChild(dialog, "restoreTaskProgress").visible)
        findChild(dialog, "cancelPackageRestore").clicked()
        compare(projectController.packageRestoreStatus.state, "cancelling")
        tryCompare(projectController, "packageRestoreBusy", false, 10000)
        compare(projectController.packageRestoreStatus.state, "cancelled")
        verify(dialog.visible && !dialog.hasPreview)
        compare(projectController.projects.length, 1)
        compare(projectController.libraryRoot, originalLibrary)
        dialog.prepare()
        tryCompare(dialog, "hasPreview", true)
        verify(!findChild(dialog, "restoreAcknowledgement").checked)
        findChild(dialog, "restoreAcknowledgement").checked = true
        findChild(dialog, "confirmPackageRestore").clicked()
        tryCompare(dialog, "visible", false, 10000)
        compare(projectController.packageRestoreStatus.state, "completed")
        compare(projectController.projects.length, 2)
    }
    function test_previewCancellationKeyboardRetryAndConfirmation() {
        var dialog = openDialog()
        dialog.prepare()
        verify(dialog.inspecting && dialog.running && !dialog.hasPreview)
        verify(findChild(dialog, "restoreTaskProgress").visible)
        verify(!findChild(dialog, "confirmPackageRestore").enabled)
        keyClick(Qt.Key_Escape)
        tryCompare(projectController, "packageRestorePreviewBusy", false, 10000)
        compare(projectController.packageRestorePreviewStatus.state, "cancelled")
        verify(dialog.visible && !dialog.hasPreview)
        compare(projectController.projects.length, 1)
        compare(projectController.libraryRoot, originalLibrary)
        var prepare = findChild(dialog, "prepareRestorePreview")
        for (var i = 0; i < 20 && !prepare.activeFocus; ++i) keyClick(Qt.Key_Tab)
        verify(prepare.activeFocus)
        keyClick(Qt.Key_Space)
        tryCompare(dialog, "hasPreview", true)
        tryCompare(findChild(dialog, "restorePreviewText"), "activeFocus", true)
        verify(!findChild(dialog, "restoreAcknowledgement").checked)
        verify(!findChild(dialog, "confirmPackageRestore").enabled)
        grabImage(appWindow.contentItem).save(documentImportScreenshotPath + ".restore-preview.png")
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
        compare(Object.keys(projectController.packageRestorePreview).length, 0)
    }
    function test_previewInputChangesAndCloseDiscardOldResults() {
        var dialog = openDialog()
        dialog.prepare()
        var copyName = findChild(dialog, "restoreCopyName")
        copyName.text = "检查期间更新的名称"
        tryCompare(projectController, "packageRestorePreviewBusy", false, 10000)
        compare(projectController.packageRestorePreviewStatus.state, "cancelled")
        verify(!dialog.hasPreview)
        dialog.prepare()
        dialog.destination = fileUrl(documentExportDirectory)
        tryCompare(projectController, "packageRestorePreviewBusy", false, 10000)
        compare(projectController.packageRestorePreviewStatus.state, "cancelled")
        verify(!dialog.hasPreview)
        dialog.destination = fileUrl(originalLibrary)
        dialog.prepare()
        dialog.sourceDirectory = fileUrl(documentExportDirectory)
        tryCompare(projectController, "packageRestorePreviewBusy", false, 10000)
        compare(projectController.packageRestorePreviewStatus.state, "cancelled")
        verify(!dialog.hasPreview)
        dialog.sourceDirectory = fileUrl(packagePath)
        dialog.prepare()
        dialog.close()
        tryCompare(projectController, "packageRestorePreviewBusy", false, 10000)
        compare(projectController.packageRestorePreviewStatus.state, "cancelled")
        verify(!dialog.visible && !dialog.hasPreview)
        dialog = openDialog()
        copyName.text = "关闭后重新确认的副本"
        dialog.prepare()
        tryCompare(dialog, "hasPreview", true)
        compare(dialog.preview.projectName, "关闭后重新确认的副本")
        verify(!findChild(dialog, "confirmPackageRestore").enabled)
        compare(projectController.libraryRoot, originalLibrary)
        compare(projectController.projects.length, 1)
    }
}
