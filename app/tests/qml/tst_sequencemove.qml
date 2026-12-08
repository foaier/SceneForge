import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "SequenceMoveWorkflow"
    when: windowShown
    property var appWindow: null
    property string version: ""
    property string protectedId: ""
    property string movingId: ""
    Component { id: main; SceneForgeApp.Main { visible: true; width: 800; height: 680 } }
    function control(item, name) {
        var found = findChild(item, name)
        if (found) return found
        if (item.objectName === name) return item
        for (var child of (item.children || [])) { found = control(child, name); if (found) return found }
        return null
    }
    function snapshot() { return projectController.editSequenceSnapshot(version) }
    function graphic(color, end) { return {name:"色卡 <移动样例>", kind:"rectangle", start:"0", end:end, mode:"frames", x:0, y:0, width:1, height:1,
        color:color, text:"", fontFamily:"", fontSize:.08, bold:false, alignment:"center"} }
    function init() {
        failOnWarning(/file:.*Sequence.*Dialog.qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/move-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("跨轨移动", "", "series"))
        version = projectController.createEditSequence(projectController.editSequenceSnapshot(), "当前剪辑", "中文", 25, 1, 320, 180)
        verify(version.length > 0)
        for (var index = 0; index < 2; ++index) {
            verify(projectController.addEditSequenceTrack(snapshot(), "graphic", index ? "叠加画面" : "已确认背景"))
            var track = snapshot().sequence.graphicTracks[index].id
            verify(projectController.saveEditSequenceGraphic(snapshot(), track, "", graphic(index ? "#FF0000FF" : "#FFFF0000", index ? "100" : "150")))
        }
        protectedId = snapshot().sequence.graphicTracks[0].clips[0].id
        movingId = snapshot().sequence.graphicTracks[1].clips[0].id
        verify(projectController.setEditSequenceLocked(snapshot(), snapshot().sequence.graphicTracks[0].id, true))
        appWindow = main.createObject(null); verify(appWindow !== null)
        appWindow.requestActivate(); tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        sequencePreviewController.cancel(); tryCompare(sequencePreviewController, "busy", false, 15000); sequencePreviewController.reset()
        sequenceSourceController.cancel(); tryCompare(sequenceSourceController, "busy", false, 15000)
        if (appWindow) appWindow.destroy()
        appWindow = null
        projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }
    function manager() { var m = findChild(appWindow, "sequenceManagerDialog"); m.showManager(version); tryCompare(m, "opened", true); return m }
    function editor(m) {
        control(m.contentItem, "openSequenceMove").clicked()
        var d = findChild(appWindow, "sequenceMoveDialog"); tryCompare(d, "opened", true); verify(d.report.ready, d.localError); return d
    }
    function field(d, name) { var item = control(d.contentItem, name); verify(item !== null, name); return item }
    function apply(d) {
        field(d, "previewSequenceMove").clicked(); verify(d.impact.ready, d.localError)
        field(d, "confirmSequenceMove").checked = true; field(d, "applySequenceMove").clicked(); verify(!d.stale, d.localError)
    }
    function test_selectionImpactConfirmationUndo() {
        var m = manager(), d = editor(m), before = JSON.stringify(snapshot().sequence.graphicTracks)
        var members = field(d, "sequenceMoveMembers"); members.forceActiveFocus(); members.currentIndex = 0; keyClick(Qt.Key_Space)
        compare(d.selectedIds.length, 1); compare(d.selectedIds[0], protectedId)
        field(d, "previewSequenceMove").clicked(); verify(d.impact.ready); verify(!d.impact.canApply); compare(d.impact.skipped, 1)
        verify(!field(d, "applySequenceMove").enabled)
        field(d, "selectAllSequenceMove").clicked(); compare(d.selectedIds.length, 2)
        field(d, "sequenceMoveOffset").text = "25"; field(d, "previewSequenceMove").clicked()
        verify(d.impact.ready, d.localError); compare(d.impact.moved, 1); compare(d.impact.skipped, 1)
        compare(d.impact.changes[0].before, d.impact.changes[0].after); verify(d.impact.changes[0].skipped)
        compare(JSON.stringify(snapshot().sequence.graphicTracks), before); verify(!field(d, "applySequenceMove").enabled)
        field(d, "confirmSequenceMove").checked = true; field(d, "sequenceMoveOffset").text = "26"
        verify(!d.impact.ready && !field(d, "confirmSequenceMove").checked && !field(d, "applySequenceMove").enabled)
        field(d, "sequenceMoveOffset").text = "25"; apply(d)
        var moved = snapshot().sequence.graphicTracks
        compare(moved[0].clips[0].start.numerator, "0"); compare(moved[1].clips[0].start.numerator, "1")
        d.close(); control(m.contentItem, "undoSequence").clicked(); compare(JSON.stringify(snapshot().sequence.graphicTracks), before)
        control(m.contentItem, "redoSequence").clicked(); compare(snapshot().sequence.graphicTracks[1].clips[0].start.numerator, "1")
    }
    function test_smallWindowKeyboardAndStalePreview() {
        appWindow.height = 620
        var m = manager(), d = editor(m)
        field(d, "selectAllSequenceMove").clicked(); field(d, "sequenceMoveOffset").text = "25"
        field(d, "previewSequenceMove").clicked(); verify(d.impact.ready, d.localError)
        for (var name of ["sequenceMoveMembers", "sequenceMoveOffset", "previewSequenceMove", "sequenceMoveChanges", "confirmSequenceMove"]) {
            var item = field(d, name); item.forceActiveFocus(); tryCompare(item, "activeFocus", true)
            verify(accessibilityTestProbe.accessibleState(item).name.length > 0, name)
            tryVerify(function() { var p = item.mapToItem(d.contentItem, 0, 0); return p.y >= -1 && p.y + item.height <= d.contentItem.height + 1 }, 3000)
        }
        var changes = field(d, "sequenceMoveChanges"); changes.forceActiveFocus(); changes.currentIndex = 0; keyClick(Qt.Key_Down)
        compare(changes.currentIndex, 1)
        waitForRendering(appWindow.contentItem)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".sequence-move.png").saved)
        field(d, "confirmSequenceMove").checked = true
        verify(projectController.renameEditSequence(snapshot(), "其他窗口修改")); verify(d.stale && !d.impact.ready)
        verify(!field(d, "applySequenceMove").enabled); d.applyMove(); verify(d.localError.length > 0)
        d.refresh(); verify(!d.stale); compare(d.selectedIds.length, 0)
        d.choose(movingId, true); field(d, "sequenceMoveOffset").text = "-1"; field(d, "previewSequenceMove").clicked()
        verify(!d.impact.ready && d.localError.length > 0); compare(snapshot().sequence.graphicTracks[1].clips[0].start.numerator, "0")
        verify(projectController.createEpisode("切换分集")); tryCompare(d, "visible", false)
    }
    function test_actualPictureCutBoundaryAfterMove() {
        verify(sequencePlaybackAvailable)
        var m = manager(), d = editor(m); field(d, "selectAllSequenceMove").clicked(); field(d, "sequenceMoveOffset").text = "25"; apply(d); d.close()
        control(m.contentItem, "openSequencePreview").clicked()
        var p = findChild(appWindow, "sequencePreviewDialog"); tryCompare(p, "opened", true)
        control(p.footer, "startSequencePreview").clicked(); tryCompare(sequencePreviewController, "status", "playing", 30000)
        sequencePreviewController.pause(true); tryCompare(sequencePreviewController, "status", "paused", 5000)
        var picture = control(p.contentItem, "sequencePreviewImage")
        function pixel() { var point = picture.mapToItem(appWindow.contentItem, picture.width / 2, picture.height / 2)
            return accessibilityTestProbe.windowPixel(appWindow, point.x, point.y) }
        verify(sequencePreviewController.seekFrame(24)); tryCompare(sequencePreviewController, "positionFrame", 24, 5000)
        tryVerify(function() { var c = pixel(); return c.valid && c.red >= 250 && c.blue <= 3 }, 5000)
        verify(sequencePreviewController.stepFrame(1)); tryCompare(sequencePreviewController, "positionFrame", 25, 5000)
        tryVerify(function() { var c = pixel(); return c.valid && c.blue >= 250 && c.red <= 3 }, 5000)
        verify(sequencePreviewController.seekFrame(125)); tryCompare(sequencePreviewController, "positionFrame", 125, 5000)
        tryVerify(function() { var c = pixel(); return c.valid && c.red >= 250 && c.blue <= 3 }, 5000)
        control(p.footer, "stopSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 15000); p.close()
    }
    function test_realVideoAndAudioMoveThroughWorker() {
        verify(sequenceProbeAvailable && sequencePlaybackAvailable)
        verify(projectController.createScene()); var scene = projectController.scenes[0].id
        verify(projectController.createShot(scene)); var shot = projectController.shots[0].id
        verify(projectController.importShotMediaAsset(shot, "video", localRec709VideoFixture, "video_candidate"))
        verify(projectController.importShotMediaAsset(shot, "audio", localWaveFixture, "audio_other"))
        for (var type of ["video", "audio"]) {
            var s = snapshot(), choice = sequenceSourceController.choices(s, type)[0]
            var track = type === "video" ? s.sequence.videoTracks[0] : s.sequence.audioTracks[0]
            verify(sequenceSourceController.add(s, track.id, choice.key, 0, 0))
            tryCompare(sequenceSourceController, "busy", false, 15000); compare(sequenceSourceController.status, "completed", sequenceSourceController.message)
        }
        var oldVideo = snapshot().sequence.videoTracks[0].clips[0], oldAudio = snapshot().sequence.audioTracks[0].clips[0]
        var m = manager(), d = editor(m); d.choose(oldVideo.id, true); d.choose(oldAudio.id, true)
        field(d, "sequenceMoveOffset").text = "200"; apply(d); d.close()
        var sequence = snapshot().sequence
        compare(sequence.videoTracks[0].clips[0].startFrame, 200); compare(sequence.audioTracks[0].clips[0].startSample, 384000)
        compare(sequence.videoTracks[0].clips[0].sourceIn, oldVideo.sourceIn); compare(sequence.videoTracks[0].clips[0].sourceOut, oldVideo.sourceOut)
        compare(sequence.audioTracks[0].clips[0].sourceIn, oldAudio.sourceIn); compare(sequence.audioTracks[0].clips[0].sourceOut, oldAudio.sourceOut)
        var p = findChild(appWindow, "sequencePreviewDialog"); p.showPreview(snapshot(), 200); tryCompare(p, "opened", true)
        verify(p.previewPlan.ready, p.previewPlan.error)
        control(p.footer, "startSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 30000)
        compare(sequencePreviewController.status, "completed", sequencePreviewController.message); p.close()
    }
}
