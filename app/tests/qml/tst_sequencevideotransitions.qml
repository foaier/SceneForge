import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "SequenceVideoTransitionsWorkflow"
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
        verify(projectController.setLibraryRoot(documentExportDirectory + "/transitions-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("画面转场", "", "series")); verify(projectController.createScene()); verify(projectController.createShot(projectController.scenes[0].id))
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
        control(manager.contentItem, "openSequenceVideoTransitions").clicked()
        var d = findChild(appWindow, "sequenceVideoTransitionsDialog"); tryCompare(d, "opened", true); verify(d.report.ready, d.localError); return d
    }
    function apply(d, remove) {
        field(d, remove ? "removeSequenceTransition" : "previewSequenceTransition").clicked(); verify(d.impact.ready && d.impact.canApply, d.localError)
        var confirm = field(d, "confirmSequenceTransition"); confirm.forceActiveFocus(); tryCompare(confirm, "activeFocus", true)
        keyClick(Qt.Key_Space); verify(confirm.checked); field(d, "applySequenceTransition").clicked(); verify(!d.stale, d.localError)
    }
    function test_confirmationKeyboardPersistenceAndRemoval() {
        source(); var d = editor(), original = JSON.stringify(snapshot().sequence), name = field(d, "sequenceTransitionName")
        name.forceActiveFocus(); tryCompare(name, "activeFocus", true); keyClick(Qt.Key_A, Qt.ControlModifier); keyClick(Qt.Key_F); keyClick(Qt.Key_Tab)
        field(d, "sequenceTransitionAfter").text = "5"; field(d, "previewSequenceTransition").clicked(); verify(d.impact.ready, d.localError)
        compare(JSON.stringify(snapshot().sequence), original)
        var confirm = field(d, "confirmSequenceTransition"); confirm.forceActiveFocus(); keyClick(Qt.Key_Space); verify(confirm.checked)
        field(d, "sequenceTransitionAfter").text = "6"; verify(!d.impact.ready && !confirm.checked); apply(d)
        compare(snapshot().sequence.formatVersion, 19); compare(snapshot().sequence.videoTransitions[0].name, "f")
        var after = field(d, "sequenceTransitionAfter"); after.forceActiveFocus(); waitForRendering(appWindow.contentItem)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".sequence-video-transitions.png").saved)
        d.close(); var path = projectController.currentProjectPath, saved = JSON.stringify(snapshot().sequence)
        verify(projectController.closeProject() && projectController.openProject(path)); compare(JSON.stringify(snapshot().sequence), saved)
        verify(projectController.undoEditSequence(snapshot())); verify(!(snapshot().sequence.videoTransitions || []).length)
        verify(projectController.redoEditSequence(snapshot())); d = editor(); compare(field(d, "sequenceTransitionAfter").text, "6")
        field(d, "sequenceTransitionEnabled").checked = false; apply(d); compare(snapshot().sequence.videoTransitions[0].enabled, false)
        field(d, "sequenceTransitionEnabled").checked = true; apply(d); compare(snapshot().sequence.videoTransitions[0].enabled, true)
        apply(d, true); verify(!(snapshot().sequence.videoTransitions || []).length)
        verify(projectController.undoEditSequence(snapshot())); compare(snapshot().sequence.videoTransitions.length, 1)
    }
    function test_realFadePlayback() {
        source(); var d = editor(); field(d, "sequenceTransitionAfter").text = "10"; apply(d)
        control(d.footer, "previewSavedSequenceTransitions").clicked()
        var p = findChild(appWindow, "sequencePreviewDialog"); tryCompare(p, "opened", true)
        control(p.footer, "startSequencePreview").clicked(); tryCompare(sequencePreviewController, "status", "playing", 30000)
        sequencePreviewController.pause(true); tryCompare(sequencePreviewController, "status", "paused", 5000)
        var picture = control(p.contentItem, "sequencePreviewImage")
        function pixel() { var point = picture.mapToItem(appWindow.contentItem, picture.width * .25, picture.height * .5); return accessibilityTestProbe.windowPixel(appWindow, point.x, point.y) }
        verify(sequencePreviewController.seekFrame(0)); tryCompare(sequencePreviewController, "positionFrame", 0, 5000)
        tryVerify(function() { var c = pixel(); return c.valid && c.red < 4 && c.green < 4 && c.blue < 4 }, 5000)
        verify(sequencePreviewController.seekFrame(9)); tryCompare(sequencePreviewController, "positionFrame", 9, 5000)
        tryVerify(function() { var c = pixel(); return c.valid && Math.max(c.red, c.green, c.blue) > 80 }, 5000)
        control(p.footer, "stopSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 15000); p.close()
        field(d, "sequenceTransitionAfter").text = "1"; field(d, "previewSequenceTransition").clicked(); verify(!d.impact.ready && d.localError.length > 0)
    }
    function test_missingEndpointAndStaleScope() {
        source(); var d = editor(); field(d, "sequenceTransitionAfter").text = "6"; apply(d)
        var clip = snapshot().sequence.videoTracks[0].clips[0].id
        verify(projectController.removeEditSequenceClip(snapshot(), clip, true)); verify(d.stale); verify(!field(d, "applySequenceTransition").enabled)
        d.refresh(); verify(d.report.playbackError.length > 0)
        var right = field(d, "sequenceTransitionRight"); compare(right.model[right.currentIndex].id, clip)
        verify(right.model[right.currentIndex].label.indexOf("已缺失") >= 0)
        field(d, "sequenceTransitionEnabled").checked = false; apply(d); compare(d.report.playbackError, "")
        field(d, "sequenceTransitionEnabled").checked = true; field(d, "previewSequenceTransition").clicked(); verify(!d.impact.ready)
        apply(d, true); verify(!(snapshot().sequence.videoTransitions || []).length)
        verify(projectController.createEpisode("其他分集")); tryCompare(d, "visible", false)
    }
    function test_emptyProjectAndManagerClose() {
        var d = editor(); verify(!field(d, "previewSequenceTransition").enabled)
        findChild(appWindow, "sequenceManagerDialog").close(); tryCompare(d, "visible", false)
    }
}
