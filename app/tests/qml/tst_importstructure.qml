import QtQuick
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "ImportStructureWorkflow"
    when: windowShown
    property var appWindow: null
    Component { id: windowComponent; SceneForgeApp.Main { visible: true; width: 900; height: 620 } }
    function init() {
        failOnWarning(/Binding loop|ReferenceError|TypeError/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/structure-" + Date.now() + "-" + Math.random()))
        appWindow = windowComponent.createObject(null)
        appWindow.requestActivate()
        tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        documentImportController.cancel()
        if (projectController.hasOpenProject) { projectController.markSaved(); verify(projectController.closeProject()) }
        appWindow.destroy(); appWindow = null
    }
    function openSuggestions() {
        verify(documentImportController.begin(documentImportFixture))
        let dialog = findChild(appWindow, "documentImportDialog")
        dialog.open()
        tryCompare(documentImportController, "state", "review", 15000)
        let model = documentImportController.reviewModel
        verify(model.edit(0, "unstructured_text", "内景 车站 - 夜", true))
        verify(model.edit(1, "unstructured_text", "小明：你好 <tag>", true))
        dialog.loadEditor()
        let button = findChild(dialog, "suggestImportStructure")
        button.forceActiveFocus(); keyClick(Qt.Key_Space)
        let suggestions = findChild(dialog, "importStructureDialog")
        tryCompare(suggestions, "opened", true)
        return suggestions
    }
    function test_keyboardSelectionAndCancel() {
        let dialog = openSuggestions()
        let model = documentImportController.reviewModel
        let before = model.count
        let list = findChild(dialog, "importStructureChoices")
        tryCompare(list, "activeFocus", true)
        let accessible = accessibilityTestProbe.accessibleState(list)
        compare(accessible.name, "结构识别候选")
        compare(accessible.focusable, true)
        compare(accessible.focused, true)
        keyClick(Qt.Key_Space)
        compare(dialog.selectedRows.length, 1)
        keyClick(Qt.Key_Down); keyClick(Qt.Key_Space)
        compare(dialog.selectedRows.length, 2)
        let firstAccessible = accessibilityTestProbe.accessibleState(list.itemAtIndex(0))
        compare(firstAccessible.checkable, true)
        compare(firstAccessible.checked, true)
        verify(firstAccessible.name.length > 0)
        compare(model.count, before)
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
        compare(model.count, before)
        compare(documentImportController.state, "review")
        compare(projectController.hasOpenProject, false)
        let button = findChild(appWindow, "suggestImportStructure")
        tryCompare(button, "activeFocus", true)
        keyClick(Qt.Key_Space)
        tryCompare(dialog, "opened", true)
        compare(dialog.selectedRows.length, 0)
        keyClick(Qt.Key_Space); keyClick(Qt.Key_Down); keyClick(Qt.Key_Space)
        let apply = findChild(dialog, "applyImportStructure")
        for (let i = 0; i < 12 && !apply.activeFocus; ++i) keyClick(Qt.Key_Tab)
        verify(apply.activeFocus)
        grabImage(appWindow.contentItem).save(documentImportScreenshotPath + ".structure.png")
        keyClick(Qt.Key_Space)
        tryCompare(dialog, "visible", false)
        compare(model.count, before + 1)
        compare(model.block(0).type, "scene_heading")
        compare(model.block(1).type, "character")
        compare(model.block(2).text, "你好 <tag>")
        compare(documentImportController.canConfirm, false)
        let candidate = findChild(appWindow, "importCandidateText")
        compare(accessibilityTestProbe.accessibleState(candidate).name, "校正后的段落文字")
    }
    function test_staleAndAcknowledgement() {
        let dialog = openSuggestions()
        let model = documentImportController.reviewModel
        let before = model.count
        keyClick(Qt.Key_Space)
        verify(model.edit(1, "unstructured_text", "改动后的文字", true))
        findChild(dialog, "applyImportStructure").clicked()
        verify(dialog.errorMessage.length > 0)
        compare(model.count, before)
        compare(model.block(0).type, "unstructured_text")
        keyClick(Qt.Key_Escape)
        model.reviewAll(); documentImportController.acknowledged = true
        compare(documentImportController.canConfirm, true)
        verify(model.edit(0, "action", "最后修改", true))
        compare(documentImportController.acknowledged, false)
        compare(documentImportController.canConfirm, false)
    }
}
