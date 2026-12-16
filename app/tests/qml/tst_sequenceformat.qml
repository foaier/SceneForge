import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "SequenceFormatWorkflow"
    when: windowShown
    property var appWindow: null
    property string version: ""
    Component { id: main; SceneForgeApp.Main { visible: true; width: 1100; height: 900 } }
    function control(item, name) {
        var found = findChild(item, name)
        if (found) return found
        if (item.objectName === name) return item
        for (var child of (item.children || [])) { found = control(child, name); if (found) return found }
        return null
    }
    function snapshot() { return projectController.editSequenceSnapshot(version) }
    function init() {
        failOnWarning(/file:.*Sequence.*Dialog.qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/format-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("版本规格", "", "series"))
        version = projectController.createEditSequence(projectController.editSequenceSnapshot(), "原版", "中文", 25, 1, 320, 180)
        verify(version.length > 0)
        appWindow = main.createObject(null); verify(appWindow !== null)
        waitForRendering(appWindow.contentItem)
        appWindow.requestActivate(); tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        sequenceFormatInspector.cancel(); tryCompare(sequenceFormatInspector, "busy", false, 15000); sequenceFormatInspector.reset()
        if (appWindow) appWindow.destroy()
        appWindow = null
        projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }
    function openFormat() {
        control(appWindow.contentItem, "openSequenceManager").clicked()
        var manager = findChild(appWindow, "sequenceManagerDialog"); tryCompare(manager, "opened", true)
        control(manager.contentItem, "openSequenceFormat").clicked()
        var dialog = findChild(appWindow, "sequenceFormatDialog"); tryCompare(dialog, "opened", true)
        return dialog
    }
    function target(dialog) {
        control(dialog.contentItem, "sequenceFormatWidth").text = "1080"
        control(dialog.contentItem, "sequenceFormatHeight").text = "1920"
        control(dialog.contentItem, "sequenceFormatRateNumerator").text = "30000"
        control(dialog.contentItem, "sequenceFormatRateDenominator").text = "1001"
        control(dialog.contentItem, "sequenceFormatChannels").currentIndex = 0
    }
    function review(dialog) {
        control(dialog.contentItem, "previewSequenceFormat").clicked()
        verify(dialog.review.ready, dialog.localError)
    }
    function test_previewConfirmApplyUndoAndIndependentCopy() {
        var copy = projectController.copyEditSequence(snapshot(), "副本"); verify(copy.length > 0)
        var copyContent = JSON.stringify(projectController.editSequenceSnapshot(copy).sequence)
        var dialog = openFormat(), before = JSON.stringify(snapshot())
        target(dialog); review(dialog)
        compare(JSON.stringify(snapshot()), before)
        compare(dialog.review.aspect, "9:16")
        var save = control(dialog.footer, "saveSequenceFormat"), consent = control(dialog.contentItem, "confirmSequenceFormat")
        verify(!save.enabled); consent.checked = true; verify(save.enabled)
        control(dialog.contentItem, "sequenceFormatWidth").text = "720"
        verify(!consent.checked); verify(!save.enabled); verify(!dialog.review.ready)
        control(dialog.contentItem, "sequenceFormatWidth").text = "1080"
        review(dialog); consent.checked = true; save.clicked(); tryCompare(dialog, "visible", false)
        compare(snapshot().sequence.channels, 1); compare(snapshot().sequence.width, 1080)
        compare(snapshot().sequence.frameRate.numerator, 30000)
        compare(JSON.stringify(projectController.editSequenceSnapshot(copy).sequence), copyContent)
        var manager = findChild(appWindow, "sequenceManagerDialog")
        control(manager.contentItem, "undoSequence").clicked()
        compare(snapshot().sequence.channels || 2, 2); compare(snapshot().sequence.width, 320)
        control(manager.contentItem, "redoSequence").clicked(); compare(snapshot().sequence.channels, 1)
    }
    function test_invalidDraftStaleAndKeyboard() {
        var dialog = openFormat(); target(dialog)
        control(dialog.contentItem, "sequenceFormatRateNumerator").text = "29.97"
        control(dialog.contentItem, "previewSequenceFormat").clicked()
        verify(!dialog.review.ready); verify(dialog.localError.length > 0)
        compare(control(dialog.contentItem, "sequenceFormatWidth").text, "1080")
        target(dialog); review(dialog)
        for (var name of ["sequenceFormatWidth", "sequenceFormatHeight", "sequenceFormatRateNumerator",
                          "sequenceFormatRateDenominator", "sequenceFormatChannels", "sequenceFormatChanges"]) {
            var item = control(dialog.contentItem, name)
            verify(accessibilityTestProbe.accessibleState(item).name.length > 0)
            item.forceActiveFocus(); tryCompare(item, "activeFocus", true)
        }
        waitForRendering(appWindow.contentItem)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".sequence-format.png").saved)
        control(dialog.contentItem, "confirmSequenceFormat").checked = true
        verify(projectController.renameEditSequence(snapshot(), "新修订")); verify(dialog.stale)
        verify(!control(dialog.contentItem, "previewSequenceFormat").enabled)
        verify(!control(dialog.footer, "saveSequenceFormat").enabled)
        keyClick(Qt.Key_Escape); tryCompare(dialog, "visible", false)
    }
    function test_createIndependentAspectVersion() {
        var before = JSON.stringify(snapshot().sequence), dialog = openFormat()
        target(dialog)
        control(dialog.contentItem, "copySequenceWithFormat").checked = true
        control(dialog.contentItem, "sequenceFormatCopyName").text = "竖屏交付"
        review(dialog)
        control(dialog.contentItem, "confirmSequenceFormat").checked = true
        control(dialog.footer, "saveSequenceFormat").clicked()
        tryCompare(dialog, "visible", false)
        compare(projectController.editSequences.length, 2)
        var created = projectController.editSequences.find(item => item.versionId !== version)
        compare(projectController.editSequenceSnapshot(created.versionId).sequence.width, 1080)
        compare(projectController.editSequenceSnapshot(created.versionId).sequence.height, 1920)
        compare(JSON.stringify(snapshot().sequence), before)
        verify(projectController.compareEditSequenceVersion(snapshot(), created.versionId).ready)
    }
    function test_actualSourceAndDeliveryComparison() {
        verify(projectController.createScene()); verify(projectController.createShot(projectController.scenes[0].id))
        verify(projectController.importShotMediaAsset(projectController.shots[0].id, "audio", localWaveFixture, "audio_other"))
        var baseline = snapshot(), choices = sequenceSourceController.choices(baseline, "audio")
        verify(choices.length > 0)
        verify(sequenceSourceController.add(baseline, baseline.sequence.audioTracks[0].id, choices[0].key, 0, 0))
        tryCompare(sequenceSourceController, "busy", false, 15000); compare(sequenceSourceController.status, "completed")
        var dialog = openFormat(); target(dialog); review(dialog)
        var before = JSON.stringify(snapshot())
        var presets = control(dialog.contentItem, "sequenceDeliveryPreset")
        presets.currentIndex = 1; presets.activated(1)
        verify(dialog.delivery.ready); compare(dialog.delivery.rows.length, 5)
        compare(control(dialog.contentItem, "sequenceFormatReviewMode").currentIndex, 2)
        verify(dialog.delivery.rows.some(function(row) { return row.different }))
        control(dialog.contentItem, "inspectSequenceFormatSources").clicked()
        tryCompare(sequenceFormatInspector, "busy", false, 15000)
        compare(sequenceFormatInspector.status, "completed"); compare(sequenceFormatInspector.rows.length, 1)
        compare(sequenceFormatInspector.rows[0].facts.channels, 1)
        compare(sequenceFormatInspector.rows[0].facts.sampleRate, 16000)
        compare(JSON.stringify(snapshot()), before)
        control(dialog.contentItem, "sequenceFormatChannels").currentIndex = 1
        compare(sequenceFormatInspector.rows.length, 0); verify(!dialog.review.ready)
        review(dialog); control(dialog.contentItem, "inspectSequenceFormatSources").clicked()
        control(dialog.contentItem, "cancelSequenceFormatInspection").clicked()
        tryCompare(sequenceFormatInspector, "busy", false, 15000); compare(sequenceFormatInspector.status, "cancelled")
        compare(sequenceFormatInspector.rows.length, 0); compare(JSON.stringify(snapshot()), before)
    }
}
