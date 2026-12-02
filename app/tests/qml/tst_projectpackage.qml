import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "ProjectPackagePreviewWorkflow"
    when: windowShown
    property var appWindow: null
    Component {
        id: windowComponent
        ApplicationWindow {
            width: 900
            height: 620
            visible: true
            SceneForgeApp.ProjectPackageDialog { projects: projectController }
        }
    }
    function init() {
        failOnWarning(/file:.*ProjectPackageDialog.qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/package-ui-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("资料包范围验证", ""))
        appWindow = windowComponent.createObject(null)
        verify(appWindow !== null)
        appWindow.requestActivate()
        tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        if (projectController.packagePreviewBusy) {
            projectController.cancelProjectPackagePreview()
            tryCompare(projectController, "packagePreviewBusy", false, 10000)
        }
        if (projectController.packageCreateBusy) {
            projectController.cancelProjectPackage()
            tryCompare(projectController, "packageCreateBusy", false, 10000)
        }
        projectController.cancelProjectPackagePreview()
        if (projectController.hasOpenProject) {
            projectController.retrySave()
            tryCompare(projectController, "saveStatus", "saved")
            verify(projectController.closeProject())
        }
        appWindow.destroy()
        appWindow = null
    }
    function test_previewRequiresConfirmationAndChangesInvalidate() {
        var dialog = findChild(appWindow, "packageContentsDialog")
        dialog.open()
        tryCompare(dialog, "opened", true)
        var story = findChild(dialog, "packageStoryCheck")
        tryCompare(story, "activeFocus", true)
        dialog.destination = "file:///" + documentExportDirectory.replace(/\\/g, "/")
        dialog.prepare()
        tryCompare(dialog, "hasPreview", true)
        var preview = findChild(dialog, "packagePreviewText")
        tryCompare(preview, "activeFocus", true)
        verify(preview.text.indexOf("保存位置") >= 0 && preview.text.indexOf("1 集") >= 0)
        var confirm = findChild(dialog, "confirmPackageExport")
        var ack = findChild(dialog, "packageAcknowledgement")
        verify(!confirm.enabled)
        for (var i = 0; i < 20 && !ack.activeFocus; ++i) keyClick(Qt.Key_Tab)
        verify(ack.activeFocus)
        keyClick(Qt.Key_Space)
        verify(confirm.enabled)
        grabImage(appWindow.contentItem).save(documentImportScreenshotPath + ".package-preview.png")
        findChild(dialog, "editPackageContents").clicked()
        compare(dialog.hasPreview, false)
        verify(!ack.checked && !confirm.enabled)
        story.checked = false
        compare(findChild(dialog, "packageVersionsCheck").checked, false)
        dialog.prepare()
        tryCompare(dialog, "hasPreview", true)
        verify(preview.text.indexOf("排除故事与剧本") >= 0 && !confirm.enabled)
        verify(projectController.updateDraftField("theme", "预览后变化"))
        tryCompare(dialog, "hasPreview", false)
        verify(!confirm.enabled)
        dialog.prepare()
        tryCompare(dialog, "hasPreview", true)
        ack.checked = true
        confirm.clicked()
        tryCompare(dialog, "visible", false)
        verify(projectController.operationMessage.indexOf("资料包已创建") >= 0)
    }
    function test_escapeDiscardsPreviewAndInvalidDestinationStaysOpen() {
        var dialog = findChild(appWindow, "packageContentsDialog")
        dialog.open()
        tryCompare(dialog, "opened", true)
        dialog.destination = "file:///" + projectController.currentProjectPath.replace(/\\/g, "/")
        dialog.prepare()
        verify(!dialog.hasPreview && projectController.errorMessage.length > 0 && dialog.visible)
        dialog.destination = "file:///" + documentExportDirectory.replace(/\\/g, "/")
        dialog.prepare()
        tryCompare(dialog, "hasPreview", true)
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
        compare(Object.keys(projectController.projectPackagePreview).length, 0)
        verify(!projectController.confirmProjectPackage())
    }
    function test_folderCancelKeepsPreview() {
        var dialog = findChild(appWindow, "packageContentsDialog")
        dialog.open()
        tryCompare(dialog, "opened", true)
        dialog.destination = "file:///" + documentExportDirectory.replace(/\\/g, "/")
        dialog.prepare()
        tryCompare(dialog, "hasPreview", true)
        var target = dialog.preview.targetPath
        var chooser = findChild(dialog, "packageDestinationDialog")
        chooser.options = FolderDialog.DontUseNativeDialog
        chooser.currentFolder = dialog.destination
        var chooseButton = findChild(dialog, "choosePackageDestination")
        for (var i = 0; i < 20 && !chooseButton.activeFocus; ++i) keyClick(Qt.Key_Tab)
        verify(chooseButton.activeFocus)
        keyClick(Qt.Key_Space)
        tryCompare(chooser, "visible", true)
        keyClick(Qt.Key_Escape)
        tryCompare(chooser, "visible", false)
        compare(dialog.preview.targetPath, target)
        tryCompare(findChild(dialog, "packagePreviewText"), "activeFocus", true)
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
    }
    function test_previewCancellationAndInputChanges() {
        var dialog = findChild(appWindow, "packageContentsDialog")
        dialog.open()
        tryCompare(dialog, "opened", true)
        var destination = "file:///" + documentExportDirectory.replace(/\\/g, "/")
        var story = findChild(dialog, "packageStoryCheck")
        for (var reason = 0; reason < 4; ++reason) {
            dialog.destination = destination
            story.checked = true
            dialog.prepare()
            verify(dialog.inspecting && !dialog.hasPreview)
            verify(!findChild(dialog, "confirmPackageExport").enabled)
            if (reason === 0) keyClick(Qt.Key_Escape)
            else if (reason === 1) dialog.destination = destination + "/"
            else if (reason === 2) story.checked = false
            else verify(projectController.updateDraftField("theme", "检查期间修改内容"))
            tryCompare(projectController, "packagePreviewBusy", false, 10000)
            compare(projectController.packagePreviewStatus.state, "cancelled")
            verify(dialog.visible && !dialog.hasPreview && !findChild(dialog, "packageAcknowledgement").checked)
        }
        dialog.prepare()
        tryCompare(dialog, "hasPreview", true)
        tryCompare(findChild(dialog, "packagePreviewText"), "activeFocus", true)
        verify(!findChild(dialog, "confirmPackageExport").enabled)
        compare(projectController.briefTheme, "检查期间修改内容")
    }
    function test_closeDuringPreviewDiscardsResult() {
        var dialog = findChild(appWindow, "packageContentsDialog")
        dialog.open()
        tryCompare(dialog, "opened", true)
        dialog.destination = "file:///" + documentExportDirectory.replace(/\\/g, "/")
        dialog.prepare()
        verify(dialog.inspecting)
        dialog.close()
        tryCompare(dialog, "visible", false)
        tryCompare(projectController, "packagePreviewBusy", false, 10000)
        compare(projectController.packagePreviewStatus.state, "cancelled")
        dialog.open()
        tryCompare(dialog, "opened", true)
        verify(!dialog.hasPreview && !findChild(dialog, "confirmPackageExport").enabled)
        dialog.prepare()
        tryCompare(dialog, "hasPreview", true)
        verify(!findChild(dialog, "packageAcknowledgement").checked)
    }
    function test_backgroundCancelRetryAndContentChange() {
        var dialog = findChild(appWindow, "packageContentsDialog")
        dialog.open()
        tryCompare(dialog, "opened", true)
        dialog.destination = "file:///" + documentExportDirectory.replace(/\\/g, "/")
        dialog.prepare()
        tryCompare(dialog, "hasPreview", true)
        findChild(dialog, "packageAcknowledgement").checked = true
        findChild(dialog, "confirmPackageExport").clicked()
        verify(dialog.running && findChild(dialog, "packageTaskProgress").visible)
        findChild(dialog, "cancelPackageCreation").clicked()
        compare(projectController.packageCreateStatus.state, "cancelling")
        tryCompare(projectController, "packageCreateBusy", false, 10000)
        compare(projectController.packageCreateStatus.state, "cancelled")
        verify(dialog.visible && !dialog.hasPreview && projectController.hasOpenProject)
        dialog.prepare()
        tryCompare(dialog, "hasPreview", true)
        verify(!findChild(dialog, "packageAcknowledgement").checked)
        findChild(dialog, "packageAcknowledgement").checked = true
        findChild(dialog, "confirmPackageExport").clicked()
        verify(projectController.updateDraftField("theme", "打包时新的想法"))
        tryCompare(projectController, "packageCreateBusy", false, 10000)
        compare(projectController.packageCreateStatus.state, "cancelled")
        verify(projectController.packageCreateStatus.contentChanged && dialog.visible)
        compare(projectController.briefTheme, "打包时新的想法")
        dialog.prepare()
        tryCompare(dialog, "hasPreview", true)
        findChild(dialog, "packageAcknowledgement").checked = true
        findChild(dialog, "confirmPackageExport").clicked()
        tryCompare(dialog, "visible", false, 10000)
        compare(projectController.packageCreateStatus.state, "completed")
        verify(projectController.operationMessage.indexOf("资料包已创建") >= 0)
    }
}
