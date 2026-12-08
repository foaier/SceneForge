import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "SequenceProductionWorkflow"
    when: windowShown
    property var appWindow: null
    property string version: ""
    property string sceneId: ""
    property string shotId: ""
    Component { id: main; SceneForgeApp.Main { visible: true; width: 800; height: 620 } }
    function control(item, name) {
        var found = findChild(item, name); if (found) return found
        if (item.objectName === name) return item
        for (var child of (item.children || [])) { found = control(child, name); if (found) return found }
        return null
    }
    function snapshot() { return projectController.editSequenceSnapshot(version) }
    function field(d, name) { var item = control(d.contentItem, name); verify(item !== null, name); return item }
    function init() {
        failOnWarning(/file:.*Sequence.*Dialog.qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/production-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("制作状态", "", "series") && projectController.createScene())
        sceneId = projectController.scenes[projectController.scenes.length-1].id
        verify(projectController.updateSceneTitle(sceneId, "车站") && projectController.createShot(sceneId))
        shotId = projectController.shots[projectController.shots.length-1].id
        verify(projectController.updateShot(shotId, "进站", "车站全景"))
        version = projectController.createEditSequence(projectController.editSequenceSnapshot(), "剪辑", "中文", 25, 1, 320, 180); verify(version.length > 0)
        appWindow = main.createObject(null); verify(appWindow !== null)
        appWindow.requestActivate(); tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        if (appWindow) { appWindow.destroy(); appWindow = null }
        projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }
    function editor() {
        var manager = findChild(appWindow, "sequenceManagerDialog"); manager.showManager(version); tryCompare(manager, "opened", true)
        field(manager, "openSequenceProduction").clicked()
        var d = findChild(appWindow, "sequenceProductionDialog"); tryCompare(d, "opened", true); verify(d.report.ready, d.localError); return d
    }
    function choose(combo, index) { combo.currentIndex = index; combo.activated(index) }
    function selectTarget(d, id) {
        var combo = field(d, "sequenceProductionTarget")
        var index = d.report.targets.findIndex(function(item) { return item.id === id }); verify(index >= 0); choose(combo, index)
    }
    function preview(d) { field(d, "previewSequenceProduction").clicked(); verify(d.impact.ready && d.impact.canApply, d.localError) }
    function apply(d) { field(d, "confirmSequenceProduction").checked = true; field(d, "applySequenceProduction").clicked(); verify(!d.stale, d.localError) }
    function save(d) { preview(d); apply(d) }
    function record(d, index) {
        var list = field(d, "sequenceProductionRecords"); list.currentIndex = index; list.forceActiveFocus(); tryCompare(list, "activeFocus", true)
        keyClick(Qt.Key_Return); compare(d.recordId, d.shownRecords[index].id)
    }
    function test_statusReviewHistoryAndMissingSource() {
        var d = editor(), original = JSON.stringify(snapshot().sequence)
        selectTarget(d, shotId); choose(field(d, "sequenceProductionStatus"), 2)
        field(d, "sequenceProductionNote").text = "补进站特写"; preview(d)
        compare(JSON.stringify(snapshot().sequence), original)
        field(d, "confirmSequenceProduction").checked = true; field(d, "sequenceProductionNote").text = "补进站和候车特写"
        verify(!d.impact.ready && !field(d, "confirmSequenceProduction").checked); save(d)
        compare(d.report.needsShot, 1)
        selectTarget(d, sceneId); choose(field(d, "sequenceProductionStatus"), 3); save(d)
        compare(d.report.completed, 1); compare(d.report.needsShot, 1)
        field(d, "sequenceProductionFilter").currentIndex = 1; compare(d.shownRecords.length, 1); record(d, 0)
        choose(field(d, "sequenceProductionStatus"), 3); save(d); compare(d.report.completed, 2)
        var saved = JSON.stringify(snapshot().sequence.productionRecords), path = projectController.currentProjectPath
        d.close(); verify(projectController.closeProject() && projectController.openProject(path)); compare(JSON.stringify(snapshot().sequence.productionRecords), saved)
        d = editor(); verify(projectController.updateShot(shotId, "进站", "镜头改为近景")); verify(d.stale)
        verify(!field(d, "applySequenceProduction").enabled); d.refresh()
        compare(d.report.needsReview, 2); compare(d.report.completed, 0)
        field(d, "sequenceProductionFilter").currentIndex = 3; compare(d.shownRecords.length, 2)
        field(d, "sequenceProductionSearch").text = "进站"; compare(d.shownRecords.length, 1); record(d, 0)
        save(d); compare(d.report.completed, 1)
        verify(projectController.removeShot(shotId)); d.refresh()
        field(d, "sequenceProductionSearch").text = "进站"; record(d, 0); verify(d.selected.missing)
        field(d, "previewSequenceProduction").clicked(); verify(!d.impact.ready && d.localError.length > 0)
        field(d, "removeSequenceProduction").clicked(); verify(d.impact.ready); d.close()
        compare(snapshot().sequence.productionRecords.length, 2)
        d = editor(); field(d, "sequenceProductionSearch").text = "进站"; record(d, 0)
        field(d, "removeSequenceProduction").clicked(); apply(d); compare(snapshot().sequence.productionRecords.length, 1)
        verify(projectController.undoEditSequence(snapshot())); compare(snapshot().sequence.productionRecords.length, 2)
        verify(projectController.redoEditSequence(snapshot())); compare(snapshot().sequence.productionRecords.length, 1)
        d.refresh(); findChild(appWindow, "sequenceManagerDialog").close(); tryCompare(d, "visible", false)
        d = editor(); verify(projectController.createEpisode("下一集")); tryCompare(d, "visible", false)
    }
    function test_replacementSelectionMissingRemovalAndFocus() {
        verify(projectController.createVisualReference(sceneId))
        var referenceId = projectController.visualReferences[projectController.visualReferences.length-1].id
        verify(projectController.importVisualImage(projectController.visualReferenceSnapshot(referenceId), visualImageFixture, {}))
        var assetId = projectController.visualReferenceSnapshot(referenceId).reference.assets[0].id
        var d = editor(); selectTarget(d, shotId); choose(field(d, "sequenceProductionStatus"), 2)
        var materials = field(d, "sequenceProductionMaterials"); compare(d.materials.length, 1)
        materials.forceActiveFocus(); tryCompare(materials, "activeFocus", true); materials.currentIndex = 0; keyClick(Qt.Key_Space)
        compare(d.replacementKeys.length, 1); save(d); record(d, 0)
        compare(d.selected.replacements[0].state, "registered")
        verify(projectController.removeVisualImage(projectController.visualReferenceSnapshot(referenceId), assetId)); verify(d.stale); d.refresh(); record(d, 0)
        compare(d.selected.replacements[0].state, "missing"); compare(d.materials.length, 1)
        materials = field(d, "sequenceProductionMaterials"); materials.forceActiveFocus(); tryCompare(materials, "activeFocus", true); materials.currentIndex = 0; keyClick(Qt.Key_Space)
        compare(d.replacementKeys.length, 0); preview(d)
        var note = field(d, "sequenceProductionNote"); note.forceActiveFocus(); tryCompare(note, "activeFocus", true)
        var previousText = note.text; keyClick(Qt.Key_Tab); verify(!note.activeFocus); compare(note.text, previousText)
        note.forceActiveFocus(); keyClick(Qt.Key_Backtab); tryCompare(field(d, "sequenceProductionStatus"), "activeFocus", true)
        for (var name of ["sequenceProductionSearch", "sequenceProductionFilter", "sequenceProductionRecords", "sequenceProductionStatus", "sequenceProductionNote", "sequenceProductionMaterials", "sequenceProductionDifferences", "confirmSequenceProduction"]) {
            var item = field(d, name); item.forceActiveFocus(); tryCompare(item, "activeFocus", true)
            verify(accessibilityTestProbe.accessibleState(item).name.length > 0, name)
            tryVerify(function() { var point = item.mapToItem(d.contentItem, 0, 0); return point.y >= -1 && point.y + item.height <= d.contentItem.height + 1 }, 3000, name)
        }
        waitForRendering(appWindow.contentItem); wait(100)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".sequence-production.png").saved)
        apply(d); compare(snapshot().sequence.productionRecords[0].replacements.length, 0)
        var original = version, copy = projectController.copyEditSequence(snapshot(), "独立版"); verify(copy.length > 0); version = copy
        d = editor(); record(d, 0); choose(field(d, "sequenceProductionStatus"), 3); save(d)
        compare(snapshot().sequence.productionRecords[0].status, "complete")
        version = original; compare(snapshot().sequence.productionRecords[0].status, "needs_shot")
    }
}
