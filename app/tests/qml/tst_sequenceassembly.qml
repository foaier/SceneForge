import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "SequenceAssemblyWorkflow"
    when: windowShown
    property var appWindow: null
    property string version: ""
    property string sourceId: ""
    property string targetId: ""
    Component { id: main; SceneForgeApp.Main { visible: true; width: 800; height: 620 } }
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
        verify(projectController.setLibraryRoot(documentExportDirectory + "/assembly-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("片段组装", "", "series"))
        version = projectController.createEditSequence(projectController.editSequenceSnapshot(), "当前剪辑", "中文", 25, 1, 320, 180)
        verify(version.length > 0)
        for (var i = 0; i < 2; ++i) {
            verify(projectController.addEditSequenceTrack(snapshot(), "graphic", i ? "来源图形" : "目标图形"))
            var track = snapshot().sequence.graphicTracks[i].id
            verify(projectController.saveEditSequenceGraphic(snapshot(), track, "", {name:i ? "来源红色 <原件>" : "目标蓝色", kind:"rectangle",
                start:"0", end:i ? "50" : "100", mode:"frames", x:0, y:0, width:1, height:1,
                color:i ? "#FFFF0000" : "#FF0000FF", text:"", fontFamily:"", fontSize:.08, bold:false, alignment:"center"}))
            if (i) verify(projectController.changeEditSequenceTrack(snapshot(), track, "来源图形", false, 0))
        }
        sourceId = snapshot().sequence.graphicTracks[1].clips[0].id; targetId = snapshot().sequence.graphicTracks[0].clips[0].id
        appWindow = main.createObject(null); verify(appWindow !== null)
        appWindow.requestActivate(); tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        sequencePreviewController.cancel(); tryCompare(sequencePreviewController, "busy", false, 15000); sequencePreviewController.reset()
        if (appWindow) appWindow.destroy()
        appWindow = null; projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }
    function field(d, name) { var item = control(d.contentItem, name); verify(item !== null, name); return item }
    function editor() {
        var m = findChild(appWindow, "sequenceManagerDialog"); m.showManager(version); tryCompare(m, "opened", true)
        control(m.contentItem, "openSequenceAssembly").clicked()
        var d = findChild(m, "sequenceAssemblyDialog"); tryCompare(d, "opened", true); verify(d.report.ready, d.localError); return d
    }
    function setup(d, operation) {
        field(d, "sequenceAssemblySource").currentIndex = d.report.items.findIndex(function(item) { return item.id === sourceId }); d.chooseSource()
        field(d, "sequenceAssemblyTrack").currentIndex = 0
        field(d, "sequenceAssemblyAction").currentIndex = operation
        field(d, "sequenceAssemblyOffset").text = "5"; field(d, "sequenceAssemblyLength").text = "25"
        field(d, "sequenceAssemblyPosition").text = "30"
    }
    function apply(d) {
        field(d, "previewSequenceAssembly").clicked(); verify(d.impact.ready && d.impact.canApply, d.localError)
        field(d, "confirmSequenceAssembly").checked = true; field(d, "applySequenceAssembly").clicked(); verify(!d.stale, d.localError)
    }
    function test_insertPreviewScopeAndUndo() {
        var before = JSON.stringify(snapshot().sequence.graphicTracks), d = editor(); setup(d, 1)
        var ripple = field(d, "sequenceAssemblyRipple"); tryCompare(ripple, "visible", true); waitForRendering(appWindow.contentItem)
        ripple.forceActiveFocus(); tryCompare(ripple, "activeFocus", true)
        ripple.currentIndex = ripple.model.findIndex(function(item) { return item.id === snapshot().sequence.graphicTracks[1].id })
        verify(ripple.currentIndex >= 0); keyClick(Qt.Key_Space); compare(d.rippleIds.length, 1)
        field(d, "previewSequenceAssembly").clicked(); verify(d.impact.ready, d.localError)
        compare(JSON.stringify(snapshot().sequence.graphicTracks), before); verify(!field(d, "applySequenceAssembly").enabled)
        field(d, "confirmSequenceAssembly").checked = true; field(d, "sequenceAssemblyLength").text = "24"
        verify(!d.impact.ready && !field(d, "confirmSequenceAssembly").checked)
        field(d, "sequenceAssemblyLength").text = "25"; apply(d)
        compare(snapshot().sequence.graphicTracks[0].clips.length, 3); compare(snapshot().sequence.graphicTracks[1].clips.length, 2)
        d.close(); verify(projectController.undoEditSequence(snapshot())); compare(JSON.stringify(snapshot().sequence.graphicTracks), before)
        verify(projectController.redoEditSequence(snapshot())); compare(snapshot().sequence.graphicTracks[0].clips.length, 3)
    }
    function test_copyAndReplacementDuration() {
        var copy = projectController.copyEditSequence(snapshot(), "独立版本"); verify(copy.length > 0)
        var independent = JSON.stringify(projectController.editSequenceSnapshot(copy).sequence)
        var d = editor(); setup(d, 0); field(d, "sequenceAssemblyPosition").text = "120"; apply(d)
        compare(snapshot().sequence.graphicTracks[0].clips.length, 2)
        verify(projectController.undoEditSequence(snapshot())); d.refresh(); setup(d, 3)
        field(d, "sequenceAssemblyTarget").currentIndex = 0; field(d, "previewSequenceAssembly").clicked()
        verify(!d.impact.ready && d.localError.length > 0); compare(snapshot().sequence.graphicTracks[0].clips[0].id, targetId)
        field(d, "sequenceAssemblyPreserve").checked = false; apply(d)
        var replaced = snapshot().sequence.graphicTracks[0].clips[0]
        compare(replaced.id, targetId); compare(replaced.color, "#FFFF0000"); compare(replaced.end.numerator, "1")
        compare(JSON.stringify(projectController.editSequenceSnapshot(copy).sequence), independent)
    }
    function test_staleLockKeyboardAndReopen() {
        var d = editor(); setup(d, 2); field(d, "previewSequenceAssembly").clicked(); verify(d.impact.ready, d.localError)
        for (var name of ["sequenceAssemblyAction", "sequenceAssemblySource", "sequenceAssemblyOffset", "sequenceAssemblyLength", "sequenceAssemblyTrack", "sequenceAssemblyPosition", "sequenceAssemblyDifferences", "confirmSequenceAssembly"]) {
            var item = field(d, name); item.forceActiveFocus(); tryCompare(item, "activeFocus", true)
            verify(accessibilityTestProbe.accessibleState(item).name.length > 0, name)
            tryVerify(function() { var p = item.mapToItem(d.contentItem, 0, 0); return p.y >= -1 && p.y + item.height <= d.contentItem.height + 1 }, 3000)
        }
        waitForRendering(appWindow.contentItem)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".sequence-assembly.png").saved)
        verify(projectController.setEditSequenceLocked(snapshot(), targetId, true)); verify(d.stale && !d.impact.ready)
        d.applyAssembly(); verify(d.localError.length > 0); d.refresh(); setup(d, 2)
        field(d, "previewSequenceAssembly").clicked(); verify(!d.impact.ready && d.localError.length > 0)
        verify(projectController.setEditSequenceLocked(snapshot(), targetId, false)); d.refresh(); setup(d, 2); apply(d)
        var saved = JSON.stringify(snapshot().sequence), path = projectController.currentProjectPath; d.close()
        verify(projectController.closeProject() && projectController.openProject(path)); compare(JSON.stringify(snapshot().sequence), saved)
        d = editor(); findChild(appWindow, "sequenceManagerDialog").close(); tryCompare(d, "visible", false)
        d = editor(); setup(d, 0); verify(projectController.createEpisode("另一集")); tryCompare(d, "visible", false)
    }
    function test_actualOverwritePixels() {
        verify(sequencePlaybackAvailable); var d = editor(); setup(d, 2); apply(d); d.close()
        var p = findChild(appWindow, "sequencePreviewDialog"); p.showPreview(snapshot(), 0); tryCompare(p, "opened", true)
        control(p.footer, "startSequencePreview").clicked(); tryCompare(sequencePreviewController, "status", "playing", 30000)
        sequencePreviewController.pause(true); tryCompare(sequencePreviewController, "status", "paused", 5000)
        var picture = control(p.contentItem, "sequencePreviewImage")
        function pixel() { var point = picture.mapToItem(appWindow.contentItem, picture.width / 2, picture.height / 2)
            return accessibilityTestProbe.windowPixel(appWindow, point.x, point.y) }
        for (var frame of [29, 30, 54, 55]) {
            verify(sequencePreviewController.seekFrame(frame)); tryCompare(sequencePreviewController, "positionFrame", frame, 5000)
            var red = frame >= 30 && frame < 55
            tryVerify(function() { var c = pixel(); return c.valid && (red ? c.red >= 250 && c.blue <= 3 : c.blue >= 250 && c.red <= 3) }, 5000)
        }
        control(p.footer, "stopSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 15000); p.close()
    }
}
