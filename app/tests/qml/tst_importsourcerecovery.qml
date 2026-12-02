import QtQuick
import QtQuick.Dialogs
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "ImportSourceRecoveryWorkflow"
    when: windowShown
    property var appWindow: null
    property var importRecord: null
    Component {
        id: windowComponent
        SceneForgeApp.Main { visible: true; width: 900; height: 620 }
    }
    function init() {
        failOnWarning(/file:.*ImportSourceRecoveryDialog.qml/)
        failOnWarning(/QFSFileEngine::open: No file name specified/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/source-recovery-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("原件恢复验证", ""))
        verify(documentImportController.begin(fountainImportFixture))
        tryCompare(documentImportController, "state", "review", 15000)
        documentImportController.reviewModel.reviewAll()
        documentImportController.acknowledged = true
        verify(documentImportController.confirm(), documentImportController.errorMessage)
        importRecord = projectController.documentImports[0]
        var sourceProjectId = projectController.currentProjectId
        var output = "file:///" + documentExportDirectory.replace(/\\/g, "/")
        verify(projectController.previewProjectPackage(output, { media: false }))
        var packagePath = projectController.projectPackagePreview.targetPath
        verify(projectController.confirmProjectPackage())
        verify(projectController.closeProject())
        verify(projectController.restoreProjectPackage(packagePath))
        var restored = projectController.projects.find(item => item.id !== sourceProjectId)
        verify(restored !== undefined && projectController.openProject(restored.path))
        compare(projectController.importedSourceUrl(importRecord.id).toString(), "")
        appWindow = windowComponent.createObject(null)
        verify(appWindow !== null)
        appWindow.requestActivate()
        tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        documentImportController.cancel()
        if (projectController.hasOpenProject) {
            projectController.retrySave()
            tryCompare(projectController, "saveStatus", "saved")
            verify(projectController.closeProject())
        }
        if (appWindow !== null) appWindow.destroy()
        appWindow = null
    }
    function visualChild(item, name) {
        if (!item) return null
        if (item.objectName === name) return item
        var children = item.children || []
        for (var i = 0; i < children.length; ++i) {
            var found = visualChild(children[i], name)
            if (found) return found
        }
        return null
    }
    function recoveryEntry() {
        var name = "recoverImportSource_" + importRecord.id
        return findChild(appWindow, name) || visualChild(appWindow.contentItem, name)
    }
    function openRecovery() {
        tryVerify(function() { return recoveryEntry() !== null })
        var entry = recoveryEntry()
        entry.clicked()
        var dialog = findChild(appWindow, "importSourceRecoveryDialog")
        tryCompare(dialog, "opened", true)
        compare(dialog.targetProjectId, projectController.currentProjectId)
        compare(dialog.importId, importRecord.id)
        tryCompare(findChild(dialog, "chooseRecoverySource"), "activeFocus", true)
        return dialog
    }
    function tabTo(dialog, name) {
        var control = findChild(dialog, name)
        verify(control !== null)
        for (var i = 0; i < 20 && !control.activeFocus; ++i) keyClick(Qt.Key_Tab)
        verify(control.activeFocus, "键盘无法到达 " + name)
        return control
    }
    function test_wrongFileCanBeCorrectedAndConfirmed() {
        var dialog = openRecovery()
        var confirm = findChild(dialog, "confirmSourceRecovery")
        var originalText = projectController.scriptText
        var originalVersions = projectController.scriptVersions.length
        verify(!confirm.enabled)
        dialog.sourceFile = documentImportFixture
        tabTo(dialog, "confirmSourceRecovery")
        keyClick(Qt.Key_Space)
        verify(dialog.visible && dialog.errorText.indexOf("不一致") >= 0)
        compare(projectController.importedSourceUrl(importRecord.id).toString(), "")
        dialog.sourceFile = fountainImportFixture
        compare(dialog.errorText, "")
        grabImage(appWindow.contentItem).save(documentImportScreenshotPath + ".source-recovery.png")
        tabTo(dialog, "confirmSourceRecovery")
        keyClick(Qt.Key_Space)
        tryCompare(dialog, "visible", false)
        verify(projectController.importedSourceUrl(importRecord.id).toString().length > 0)
        compare(projectController.scriptText, originalText)
        compare(projectController.scriptVersions.length, originalVersions)
        compare(projectController.documentImports.length, 1)
        tryCompare(recoveryEntry(), "activeFocus", true)
    }
    function test_cancelPickerAndDialogKeepsSourceMissing() {
        var dialog = openRecovery()
        var picker = findChild(dialog, "recoverySourcePicker")
        picker.options = FileDialog.DontUseNativeDialog
        picker.currentFolder = "file:///" + documentExportDirectory.replace(/\\/g, "/")
        keyClick(Qt.Key_Space)
        tryCompare(picker, "visible", true)
        keyClick(Qt.Key_Escape)
        tryCompare(picker, "visible", false)
        verify(dialog.visible)
        tryCompare(findChild(dialog, "chooseRecoverySource"), "activeFocus", true)
        verify(!findChild(dialog, "confirmSourceRecovery").enabled)
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
        compare(projectController.importedSourceUrl(importRecord.id).toString(), "")
        dialog = openRecovery()
        dialog.sourceFile = fountainImportFixture
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
        compare(projectController.importedSourceUrl(importRecord.id).toString(), "")
    }
}
