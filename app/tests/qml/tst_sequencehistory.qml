import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "SequenceHistoryWorkflow"
    when: windowShown
    property var appWindow: null
    property string version: ""
    Component { id: main; SceneForgeApp.Main { visible: true; width: 1100; height: 820 } }
    function control(item, name) {
        var found = findChild(item, name)
        if (found) return found
        if (item.objectName === name) return item
        for (var child of (item.children || [])) { found = control(child, name); if (found) return found }
        return null
    }
    function currentSnapshot() { return projectController.editSequenceSnapshot(version) }
    function init() {
        failOnWarning(/file:.*Sequence.*Dialog.qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/history-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("剪辑历史", "", "series"))
        version = projectController.createEditSequence(projectController.editSequenceSnapshot(), "原版", "中文", 25, 1, 320, 180)
        verify(version.length > 0)
        appWindow = main.createObject(null); verify(appWindow !== null)
        appWindow.requestActivate(); tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        if (appWindow) appWindow.destroy()
        appWindow = null
        projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }
    function manager() {
        control(appWindow.contentItem, "openSequenceManager").clicked()
        var dialog = findChild(appWindow, "sequenceManagerDialog"); tryCompare(dialog, "opened", true)
        return dialog
    }
    function history(manager) {
        control(manager.contentItem, "openSequenceHistory").clicked()
        var dialog = findChild(appWindow, "sequenceHistoryDialog"); tryCompare(dialog, "opened", true)
        return dialog
    }
    function choose(dialog, index) {
        var targets = control(dialog.contentItem, "sequenceHistoryTarget"); targets.currentIndex = index; targets.activated(index)
        control(dialog.contentItem, "compareSequenceHistory").clicked()
        verify(dialog.comparison.ready, dialog.localError)
    }
    function test_undoRedoRestoreAndReadOnlyCompare() {
        verify(projectController.renameEditSequence(currentSnapshot(), "剪辑甲"))
        verify(projectController.renameEditSequence(currentSnapshot(), "剪辑乙"))
        var m = manager()
        control(m.contentItem, "undoSequence").clicked(); compare(m.sequence.name, "剪辑甲")
        control(m.contentItem, "redoSequence").clicked(); compare(m.sequence.name, "剪辑乙")
        var dialog = history(m); var current = currentSnapshot()
        choose(dialog, 1); compare(dialog.comparison.changes.length, 1)
        compare(JSON.stringify(currentSnapshot()), JSON.stringify(current))
        verify(!control(dialog.footer, "restoreSequenceHistory").enabled)
        var consent = control(dialog.contentItem, "confirmSequenceHistoryRestore"); consent.checked = true
        verify(control(dialog.footer, "restoreSequenceHistory").enabled)
        choose(dialog, 2); verify(!consent.checked); compare(dialog.comparison.changes[0].after, "原版")
        consent.checked = true; control(dialog.footer, "restoreSequenceHistory").clicked()
        tryCompare(dialog, "visible", false); compare(m.sequence.name, "原版")
        control(m.contentItem, "undoSequence").clicked(); compare(m.sequence.name, "剪辑乙")
    }
    function test_versionComparisonStaleAndKeyboard() {
        var copy = projectController.copyEditSequence(currentSnapshot(), "副本")
        verify(copy.length > 0)
        verify(projectController.addEditSequenceTrack(projectController.editSequenceSnapshot(copy), "audio", "新增声音"))
        var m = manager(), dialog = history(m)
        var mode = control(dialog.contentItem, "sequenceHistoryMode"); mode.currentIndex = 1; mode.activated(1)
        choose(dialog, 0); verify(dialog.comparison.changes.length >= 2)
        verify(!control(dialog.footer, "restoreSequenceHistory").visible)
        for (var name of ["sequenceHistoryMode", "sequenceHistoryTarget", "sequenceDifferences"]) {
            var item = control(dialog.contentItem, name); verify(accessibilityTestProbe.accessibleState(item).name.length > 0)
            item.forceActiveFocus(); tryCompare(item, "activeFocus", true)
        }
        waitForRendering(appWindow.contentItem)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".sequence-history.png").saved)
        verify(projectController.renameEditSequence(currentSnapshot(), "外部修改")); verify(dialog.stale)
        verify(!control(dialog.contentItem, "compareSequenceHistory").enabled)
        verify(!control(dialog.footer, "restoreSequenceHistory").enabled)
        keyClick(Qt.Key_Escape); tryCompare(dialog, "visible", false)
    }
}
