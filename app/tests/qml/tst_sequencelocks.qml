import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "SequenceLocksWorkflow"
    when: windowShown
    property var appWindow: null
    property string version: ""
    property string trackId: ""
    property string clipId: ""
    Component { id: main; SceneForgeApp.Main { visible: true; width: 800; height: 680 } }
    function control(item, name) {
        var found = findChild(item, name)
        if (found) return found
        if (item.objectName === name) return item
        for (var child of (item.children || [])) { found = control(child, name); if (found) return found }
        return null
    }
    function snapshot() { return projectController.editSequenceSnapshot(version) }
    function values() { return {name:"已确认片头", kind:"rectangle", start:"0", end:"50", mode:"frames", x:0, y:0, width:1, height:1,
        color:"#FFFF0000", text:"", fontFamily:"", fontSize:.08, bold:false, alignment:"center"} }
    function init() {
        failOnWarning(/file:.*Sequence.*Dialog.qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/locks-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("锁定保护", "", "series"))
        version = projectController.createEditSequence(projectController.editSequenceSnapshot(), "确认版", "中文", 25, 1, 320, 180)
        verify(version.length > 0); verify(projectController.addEditSequenceTrack(snapshot(), "graphic", "片头轨"))
        trackId = snapshot().sequence.graphicTracks[0].id
        verify(projectController.saveEditSequenceGraphic(snapshot(), trackId, "", values()))
        clipId = snapshot().sequence.graphicTracks[0].clips[0].id
        appWindow = main.createObject(null); verify(appWindow !== null)
        appWindow.requestActivate(); tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        sequencePreviewController.cancel(); tryCompare(sequencePreviewController, "busy", false, 15000); sequencePreviewController.reset()
        if (appWindow) appWindow.destroy()
        appWindow = null
        projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }
    function manager() { var m = findChild(appWindow, "sequenceManagerDialog"); m.showManager(version); tryCompare(m, "opened", true); return m }
    function editor(m) {
        control(m.contentItem, "openSequenceLocks").clicked()
        var d = findChild(appWindow, "sequenceLocksDialog"); tryCompare(d, "opened", true); verify(d.report.ready, d.localError); return d
    }
    function select(d, id) {
        var choice = control(d.contentItem, "sequenceLockChoice")
        choice.currentIndex = d.report.items.findIndex(function(item) { return item.id === id })
        verify(choice.currentIndex >= 0); choice.activated(choice.currentIndex)
    }
    function test_keyboardProtectionUndoAndInheritedLock() {
        var m = manager(), d = editor(m); select(d, clipId)
        var lock = control(d.contentItem, "lockSequenceObject"); lock.forceActiveFocus(); keyClick(Qt.Key_Space)
        verify(d.selected.locked); verify(!d.stale)
        var change = values(); change.end = "75"
        verify(!projectController.saveEditSequenceGraphic(snapshot(), trackId, clipId, change))
        compare(snapshot().sequence.graphicTracks[0].clips[0].end.numerator, "2")
        select(d, trackId); control(d.contentItem, "lockSequenceObject").clicked(); select(d, clipId)
        control(d.contentItem, "unlockSequenceObject").clicked()
        verify(!d.selected.locked && d.selected.inherited)
        verify(control(d.contentItem, "sequenceLockStatus").text.indexOf("所属轨道已锁定") >= 0)
        verify(!projectController.removeEditSequenceClip(snapshot(), clipId, true))
        for (var name of ["sequenceLockChoice", "lockSequenceObject"]) {
            var item = control(d.contentItem, name); verify(accessibilityTestProbe.accessibleState(item).name.length > 0)
            item.forceActiveFocus(); tryCompare(item, "activeFocus", true)
            tryVerify(function() { var p = item.mapToItem(d.contentItem, 0, 0); return p.y >= -1 && p.y + item.height <= d.contentItem.height + 1 })
        }
        waitForRendering(appWindow.contentItem)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".sequence-locks.png").saved)
        d.close(); control(m.contentItem, "undoSequence").clicked()
        verify(snapshot().sequence.lockedIds.indexOf(clipId) >= 0)
        control(m.contentItem, "redoSequence").clicked(); verify(snapshot().sequence.lockedIds.indexOf(clipId) < 0)
    }
    function test_staleWindowAndActualLockedPreview() {
        verify(sequencePlaybackAvailable)
        var m = manager(), d = editor(m); select(d, clipId)
        verify(projectController.renameEditSequence(snapshot(), "其他窗口")); verify(d.stale)
        verify(!control(d.contentItem, "lockSequenceObject").enabled)
        d.setLocked(true); verify(d.localError.length > 0)
        d.refresh(); select(d, clipId); control(d.contentItem, "lockSequenceObject").clicked()
        verify(d.selected.locked); var original = JSON.stringify(snapshot().sequence)
        d.close(); control(m.contentItem, "openSequencePreview").clicked()
        var p = findChild(appWindow, "sequencePreviewDialog"); tryCompare(p, "opened", true)
        control(p.footer, "startSequencePreview").clicked()
        tryCompare(sequencePreviewController, "status", "playing", 30000)
        sequencePreviewController.pause(true); tryCompare(sequencePreviewController, "status", "paused", 5000)
        var picture = control(p.contentItem, "sequencePreviewImage")
        tryVerify(function() { var point = picture.mapToItem(appWindow.contentItem, picture.width / 2, picture.height / 2)
            var color = accessibilityTestProbe.windowPixel(appWindow, point.x, point.y); return color.valid && color.red >= 250 && color.green <= 3 }, 5000)
        compare(JSON.stringify(snapshot().sequence), original)
        control(p.footer, "stopSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 15000)
        p.close()
    }
}
