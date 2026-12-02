import QtQuick
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "DocumentKeyboardWorkflow"
    when: windowShown
    property var appWindow: null

    Component {
        id: windowComponent
        SceneForgeApp.Main { visible: true; width: 900; height: 620 }
    }

    function init() {
        failOnWarning(/DelegateModel::cancel/)
        var library = documentExportDirectory + "/keyboard-" + Date.now() + "-" + Math.random()
        verify(projectController.setLibraryRoot(library))
        appWindow = windowComponent.createObject(null)
        verify(appWindow !== null)
        appWindow.requestActivate()
        tryCompare(appWindow, "active", true)
    }

    function cleanup() {
        documentImportController.cancel()
        if (projectController.hasOpenProject) {
            projectController.markSaved()
            verify(projectController.closeProject())
        }
        if (appWindow !== null) {
            appWindow.destroy()
            appWindow = null
        }
    }

    function openReview() {
        verify(documentImportController.begin(documentImportFixture))
        var dialog = findChild(appWindow, "documentImportDialog")
        dialog.open()
        tryCompare(documentImportController, "state", "review", 15000)
        tryCompare(dialog, "opened", true)
        tryCompare(findChild(dialog, "importBlockList"), "activeFocus", true)
        return dialog
    }

    function tabTo(dialog, name, backwards) {
        var control = findChild(dialog, name)
        verify(control !== null, name)
        var visited = []
        for (var i = 0; i < 45 && !control.activeFocus; ++i) {
            var focused = appWindow.activeFocusItem
            var description = focused ? focused.objectName || focused.toString() : "无焦点"
            if (visited.indexOf(description) < 0) visited.push(description)
            keyClick(backwards ? Qt.Key_Backtab : Qt.Key_Tab, backwards ? Qt.ShiftModifier : Qt.NoModifier)
        }
        verify(control.activeFocus, "Tab 必须能到达 " + name + "，实际经过：" + visited.join(" → "))
        return control
    }

    function test_selectionEditingAndComboEscape() {
        var dialog = openReview()
        var list = findChild(dialog, "importBlockList")
        var candidate = findChild(dialog, "importCandidateText")
        var firstText = documentImportController.reviewModel.block(0).text
        keyClick(Qt.Key_Down)
        compare(dialog.selectedBlock, 1)
        compare(candidate.text, documentImportController.reviewModel.block(1).text)
        keyClick(Qt.Key_Return)
        tryCompare(candidate, "activeFocus", true)
        keyClick(Qt.Key_A, Qt.ControlModifier)
        keyClick(Qt.Key_K)
        compare(documentImportController.reviewModel.block(1).text, "k")
        compare(documentImportController.reviewModel.block(0).text, firstText)
        keyClick(Qt.Key_Return)
        compare(dialog.visible, true)
        compare(projectController.hasOpenProject, false)

        var reviewed = tabTo(dialog, "importBlockReviewed")
        keyClick(Qt.Key_Space)
        compare(reviewed.checked, true)
        compare(documentImportController.reviewModel.block(1).reviewed, true)
        tabTo(dialog, "importBlockList", true)
        keyClick(Qt.Key_End)
        compare(dialog.selectedBlock, list.count - 1)
        keyClick(Qt.Key_Down)
        compare(dialog.selectedBlock, list.count - 1)
        compare(candidate.text, documentImportController.reviewModel.block(list.count - 1).text)
        keyClick(Qt.Key_Home)
        keyClick(Qt.Key_Up)
        compare(dialog.selectedBlock, 0)
        var type = tabTo(dialog, "importBlockType")
        keyClick(Qt.Key_Space)
        tryCompare(type.popup, "visible", true)
        keyClick(Qt.Key_Escape)
        tryCompare(type.popup, "visible", false)
        compare(dialog.visible, true)
        compare(documentImportController.state, "review")
    }

    function test_escapePreservesDraftAndNestedFocus() {
        var dialog = openReview()
        tabTo(dialog, "editImportPlan")
        keyClick(Qt.Key_Space)
        var plan = findChild(dialog, "documentImportPlanDialog")
        tryCompare(plan, "opened", true)
        tryCompare(findChild(plan, "importProjectTitle"), "activeFocus", true)
        keyClick(Qt.Key_Escape)
        tryCompare(plan, "visible", false)
        compare(dialog.visible, true)
        compare(documentImportController.state, "review")
        tryCompare(findChild(dialog, "editImportPlan"), "activeFocus", true)
        tabTo(dialog, "importCandidateText")
        keyClick(Qt.Key_A, Qt.ControlModifier)
        keyClick(Qt.Key_S)
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
        compare(documentImportController.state, "suspended")
        compare(projectController.hasOpenProject, false)
        var saved = documentImportController.savedDrafts
        compare(saved.length, 1)
        verify(documentImportController.resume(saved[0].id))
        dialog.open()
        tryCompare(findChild(dialog, "importBlockList"), "activeFocus", true)
        compare(findChild(dialog, "importCandidateText").text, "s")
        compare(documentImportController.acknowledged, false)
        compare(findChild(dialog, "confirmDocumentImport").enabled, false)
    }

    function test_keyboardConfirmation() {
        verify(projectController.createProject("键盘导入验证", ""))
        var dialog = openReview()
        var before = projectController.scriptText
        tabTo(dialog, "reviewAllImportBlocks")
        keyClick(Qt.Key_Space)
        compare(projectController.scriptText, before)
        tabTo(dialog, "importAcknowledgement")
        keyClick(Qt.Key_Space)
        compare(documentImportController.canConfirm, true)
        tabTo(dialog, "confirmDocumentImport")
        keyClick(Qt.Key_Space)
        tryCompare(dialog, "visible", false)
        compare(documentImportController.state, "accepted")
        compare(projectController.documentImports.length, 1)
        verify(projectController.scriptText !== before)
    }
    function test_existingSeriesPlan() {
        verify(projectController.createProject("多集分配", "", "series"))
        let first = projectController.currentEpisodeId
        verify(projectController.createEpisode("第二集"))
        let second = projectController.currentEpisodeId
        verify(projectController.selectEpisode(first))
        let dialog = openReview()
        let button = findChild(dialog, "editImportPlan")
        button.forceActiveFocus(); keyClick(Qt.Key_Space)
        let plan = findChild(dialog, "documentImportPlanDialog")
        tryCompare(plan, "opened", true)
        let selector = findChild(plan, "existingImportEpisode")
        selector.forceActiveFocus(); keyClick(Qt.Key_End)
        compare(selector.currentIndex, 1)
        findChild(plan, "includeExistingImportEpisode").forceActiveFocus(); keyClick(Qt.Key_Space)
        compare(documentImportController.episodePlan.length, 2)
        keyClick(Qt.Key_Escape); tryCompare(plan, "opened", false)
        findChild(dialog, "importBlockList").forceActiveFocus(); keyClick(Qt.Key_Down)
        let assignment = findChild(dialog, "importEpisodeAssignment")
        verify(assignment.visible)
        assignment.forceActiveFocus(); keyClick(Qt.Key_End)
        compare(documentImportController.reviewModel.block(1).episodeId, second)
        compare(projectController.documentImports.length, 0)
        compare(projectController.episodes.length, 2)
    }
}
