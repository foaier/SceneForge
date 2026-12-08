import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "SequenceVideoRetimeWorkflow"
    when: windowShown
    property var appWindow: null
    property string version: ""
    Component { id: main; SceneForgeApp.Main { visible: true; width: 900; height: 680 } }
    function control(item, name) {
        var found = findChild(item, name); if (found) return found
        if (item.objectName === name) return item
        for (var child of (item.children || [])) { found = control(child, name); if (found) return found }
        return null
    }
    function field(d, name) { var item = control(d.contentItem, name); verify(item !== null, name); return item }
    function snapshot() { return projectController.editSequenceSnapshot(version) }
    function init() {
        failOnWarning(/file:.*Sequence.*\.qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/video-retime-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("画面变速", "", "series")); verify(projectController.createScene()); verify(projectController.createShot(projectController.scenes[0].id))
        version = projectController.createEditSequence(projectController.editSequenceSnapshot(), "剪辑", "中文", 25, 1, 320, 180); verify(version.length > 0)
        appWindow = main.createObject(null); verify(appWindow !== null); appWindow.requestActivate(); tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        sequencePreviewController.cancel(); tryCompare(sequencePreviewController, "busy", false, 15000); sequencePreviewController.reset(); sequencePreviewController.setLoop(false)
        sequenceSourceController.cancel(); tryCompare(sequenceSourceController, "busy", false, 15000); sequenceSourceController.clearReview()
        if (appWindow) appWindow.destroy(); appWindow = null
        projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 5000); verify(projectController.closeProject())
    }
    function source() {
        verify(sequenceProbeAvailable); verify(projectController.importShotMediaAsset(projectController.shots[0].id, "video", localMulticamVideoFixtures[0], "video_reference"))
        var track = snapshot().sequence.videoTracks[0].id, choice = sequenceSourceController.choices(snapshot(), "video")[0]
        verify(sequenceSourceController.add(snapshot(), track, choice.key, 0, 0)); tryCompare(sequenceSourceController, "busy", false, 15000)
        compare(sequenceSourceController.status, "completed", sequenceSourceController.message)
    }
    function editor() {
        var manager = findChild(appWindow, "sequenceManagerDialog"); manager.showManager(version); tryCompare(manager, "opened", true)
        control(manager.contentItem, "openSequenceVideoRetime").clicked()
        var dialog = findChild(appWindow, "sequenceVideoRetimeDialog"); tryCompare(dialog, "opened", true); verify(dialog.report.ready, dialog.localError); return dialog
    }
    function apply(d) {
        field(d, "previewSequenceVideoRetime").clicked(); verify(d.impact.ready && d.impact.canApply, d.localError)
        var confirm = field(d, "confirmSequenceVideoRetime"); confirm.forceActiveFocus(); tryCompare(confirm, "activeFocus", true)
        keyClick(Qt.Key_Space); verify(confirm.checked); field(d, "applySequenceVideoRetime").clicked(); verify(!d.stale, d.localError)
    }
    function test_speedReverseConfirmationAndPersistence() {
        source(); var d = editor(), original = JSON.stringify(snapshot().sequence)
        var number = field(d, "sequenceRetimeNumerator"); number.forceActiveFocus(); tryCompare(number, "activeFocus", true)
        keyClick(Qt.Key_A, Qt.ControlModifier); keyClick(Qt.Key_2); keyClick(Qt.Key_Tab)
        field(d, "sequenceRetimeMode").currentIndex = 1
        field(d, "previewSequenceVideoRetime").clicked(); verify(d.impact.ready, d.localError); compare(JSON.stringify(snapshot().sequence), original)
        var confirm = field(d, "confirmSequenceVideoRetime"); confirm.forceActiveFocus(); keyClick(Qt.Key_Space); verify(confirm.checked)
        number.text = "3"; verify(!d.impact.ready && !confirm.checked); number.text = "2"; apply(d)
        var clip = snapshot().sequence.videoTracks[0].clips[0]
        compare(clip.retime.numerator, 2); compare(clip.retime.reverse, true); compare(clip.timelineFrames, 13)
        d.close(); var saved = JSON.stringify(snapshot().sequence), path = projectController.currentProjectPath
        verify(projectController.closeProject() && projectController.openProject(path)); compare(JSON.stringify(snapshot().sequence), saved)
        verify(projectController.undoEditSequence(snapshot())); verify(!snapshot().sequence.videoTracks[0].clips[0].retime)
        verify(projectController.redoEditSequence(snapshot())); d = editor()
        compare(field(d, "sequenceRetimeMode").currentIndex, 1); compare(field(d, "sequenceRetimeNumerator").text, "2")
        number = field(d, "sequenceRetimeNumerator"); number.text = "1"; field(d, "sequenceRetimeMode").currentIndex = 0; apply(d)
        verify(!snapshot().sequence.videoTracks[0].clips[0].retime); compare(snapshot().sequence.videoTracks[0].clips[0].timelineFrames, 25)
    }
    function test_freezeActualPlaybackAndKeyboard() {
        source(); var d = editor(); field(d, "sequenceRetimeMode").currentIndex = 2
        field(d, "sequenceRetimeFreezeFrame").text = "7"; field(d, "sequenceRetimeFreezeDuration").text = "40"; apply(d)
        compare(snapshot().sequence.videoTracks[0].clips[0].retime.freezeFrame, 7)
        var duration = field(d, "sequenceRetimeFreezeDuration"); duration.forceActiveFocus(); tryCompare(duration, "activeFocus", true); waitForRendering(appWindow.contentItem)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".sequence-video-retime.png").saved)
        control(d.footer, "previewSavedSequenceRetime").clicked()
        var p = findChild(appWindow, "sequencePreviewDialog"); tryCompare(p, "opened", true)
        control(p.footer, "startSequencePreview").clicked(); tryCompare(sequencePreviewController, "status", "playing", 30000)
        sequencePreviewController.pause(true); tryCompare(sequencePreviewController, "status", "paused", 5000)
        var picture = control(p.contentItem, "sequencePreviewImage")
        function pixel() { var point = picture.mapToItem(appWindow.contentItem, picture.width * .25, picture.height * .5); return accessibilityTestProbe.windowPixel(appWindow, point.x, point.y) }
        verify(sequencePreviewController.seekFrame(0)); tryCompare(sequencePreviewController, "positionFrame", 0, 5000)
        tryVerify(function() { var c = pixel(); return c.valid && Math.max(c.red, c.green, c.blue) > 80 }, 5000)
        var first = pixel()
        verify(sequencePreviewController.seekFrame(39)); tryCompare(sequencePreviewController, "positionFrame", 39, 5000)
        tryVerify(function() { var c = pixel(); return c.valid && c.red === first.red && c.green === first.green && c.blue === first.blue }, 5000)
        control(p.footer, "stopSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 15000); p.close()
        duration.text = "0"; field(d, "previewSequenceVideoRetime").clicked(); verify(!d.impact.ready && d.localError.length > 0)
        duration.text = "41"; verify(projectController.renameEditSequence(snapshot(), "已改变")); verify(d.stale)
        verify(!field(d, "applySequenceVideoRetime").enabled); d.refresh(); verify(!d.stale)
        findChild(appWindow, "sequenceManagerDialog").close(); tryCompare(d, "visible", false)
    }
    function test_emptyAndStaleScope() {
        var d = editor(); verify(!field(d, "previewSequenceVideoRetime").enabled); d.close()
        source(); d = editor(); field(d, "sequenceRetimeNumerator").text = "2"; field(d, "previewSequenceVideoRetime").clicked(); verify(d.impact.ready)
        verify(projectController.createEpisode("其他分集")); tryCompare(d, "visible", false)
    }
}
