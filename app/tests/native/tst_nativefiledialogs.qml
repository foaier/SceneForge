import QtQuick
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "NativeFileDialogs"
    when: windowShown
    property var appWindow: null
    Component { id: component; SceneForgeApp.Main { visible: true; width: 1000; height: 700 } }
    function init() {
        verify(projectController.setLibraryRoot(documentExportDirectory + "/native-" + Date.now()))
        appWindow = component.createObject(null)
    }
    function cleanup() {
        documentImportController.cancel()
        documentExportController.cancel()
        if (projectController.hasOpenProject) { projectController.markSaved(); verify(projectController.closeProject()) }
        appWindow.destroy(); appWindow = null
    }
    function test_openCancelAndAccept() {
        let picker = findChild(appWindow, "scriptImportFileDialog")
        verify(picker !== null)
        nativeFileDialogDriver.arm(picker.title, "", true)
        picker.open()
        tryCompare(nativeFileDialogDriver, "result", "native-cancelled", 20000)
        tryCompare(picker, "visible", false)
        compare(projectController.hasOpenProject, false)
        nativeFileDialogDriver.arm(picker.title, documentImportFixture.toString().replace("file:///", ""), false)
        picker.open()
        tryCompare(nativeFileDialogDriver, "result", "native-accepted", 20000)
        tryCompare(documentImportController, "state", "review", 15000)
        compare(documentImportController.sourceName, "representative.docx")
        compare(projectController.hasOpenProject, false)
    }
    function test_saveCancelAndAccept() {
        verify(projectController.createProject("原生保存验证", ""))
        verify(projectController.updateDraftField("scriptText", "NATIVE_DIALOG_EXPORT"))
        let dialog = findChild(appWindow, "documentExportDialog")
        dialog.open()
        tryCompare(dialog, "opened", true)
        findChild(dialog, "prepareDocumentExport").clicked()
        compare(documentExportController.state, "preview")
        documentExportController.acknowledged = true
        let picker = findChild(dialog, "exportFileDialog")
        nativeFileDialogDriver.arm(picker.title, "", true)
        picker.open()
        tryCompare(nativeFileDialogDriver, "result", "native-cancelled", 20000)
        tryCompare(picker, "visible", false)
        compare(documentExportController.state, "preview")
        let save = findChild(dialog, "saveDocumentExport")
        tryCompare(save, "activeFocus", true)
        let destination = documentExportDirectory + "/原生导出.pdf"
        nativeFileDialogDriver.arm(picker.title, destination, false)
        keyClick(Qt.Key_Space)
        tryCompare(nativeFileDialogDriver, "result", "native-accepted", 20000)
        tryCompare(documentExportController, "state", "completed", 15000)
        verify(documentExportController.outputUrl.toString().endsWith(".pdf"))
        compare(projectController.scriptText, "NATIVE_DIALOG_EXPORT")
    }
    function test_restoreFolderSelection() {
        verify(projectController.createProject("原生目录验证", ""))
        verify(projectController.previewProjectPackage("file:///" + documentExportDirectory, {media: false}))
        let packagePath = projectController.projectPackagePreview.targetPath
        verify(projectController.confirmProjectPackage())
        verify(projectController.closeProject())
        let dialog = findChild(appWindow, "packageRestoreDialog")
        dialog.open()
        tryCompare(dialog, "opened", true)
        let source = findChild(dialog, "restoreSourceFolderDialog")
        nativeFileDialogDriver.arm(source.title, "", true)
        source.open()
        tryCompare(nativeFileDialogDriver, "result", "native-cancelled", 20000)
        tryCompare(source, "visible", false)
        compare(dialog.sourceDirectory.toString(), "")
        let sourceButton = findChild(dialog, "chooseRestoreSource")
        tryCompare(sourceButton, "activeFocus", true)
        source.currentFolder = "file:///" + packagePath
        nativeFileDialogDriver.arm(source.title, "", false)
        keyClick(Qt.Key_Space)
        tryCompare(nativeFileDialogDriver, "result", "native-accepted", 20000)
        tryCompare(source, "visible", false, 10000)
        compare(decodeURIComponent(dialog.sourceDirectory.toString()).replace(/\/$/, ""), "file:///" + packagePath)
        let destination = findChild(dialog, "restoreDestinationFolderDialog")
        destination.currentFolder = "file:///" + projectController.libraryRoot
        nativeFileDialogDriver.arm(destination.title, "", false)
        destination.open()
        tryCompare(nativeFileDialogDriver, "result", "native-accepted", 20000)
        tryCompare(destination, "visible", false)
        dialog.prepare()
        tryCompare(dialog, "hasPreview", true, 15000)
        compare(projectController.hasOpenProject, false)
        dialog.close()
    }
}
