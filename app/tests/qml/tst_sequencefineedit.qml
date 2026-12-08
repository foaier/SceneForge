import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "SequenceFineEditWorkflow"
    when: windowShown
    property var appWindow: null
    property string version: ""
    property string middleId: ""
    Component { id: main; SceneForgeApp.Main { visible: true; width: 800; height: 620 } }
    function control(item, name) {
        var found = findChild(item, name); if (found) return found
        if (item.objectName === name) return item
        for (var child of (item.children || [])) { found = control(child, name); if (found) return found }
        return null
    }
    function snapshot() { return projectController.editSequenceSnapshot(version) }
    function init() {
        failOnWarning(/file:.*Sequence.*Dialog.qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/fine-edit-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("精剪", "", "series"))
        version = projectController.createEditSequence(projectController.editSequenceSnapshot(), "剪辑", "中文", 25, 1, 320, 180); verify(version.length > 0)
        verify(projectController.addEditSequenceTrack(snapshot(), "graphic", "三段图形"))
        for (var i = 0; i < 3; ++i) verify(projectController.saveEditSequenceGraphic(snapshot(), snapshot().sequence.graphicTracks[0].id, "", {
            name:"图形 " + i, kind:"rectangle", start:String(i * 20), end:String((i + 1) * 20), mode:"frames",
            x:0, y:0, width:1, height:1, color:["#FF0000FF", "#FFFF0000", "#FF00FF00"][i], text:"", fontFamily:"", fontSize:.08, bold:false, alignment:"center"}))
        middleId = snapshot().sequence.graphicTracks[0].clips[1].id
        verify(projectController.addEditSequenceTrack(snapshot(), "graphic", "其他范围"))
        verify(projectController.saveEditSequenceGraphic(snapshot(), snapshot().sequence.graphicTracks[1].id, "", {
            name:"连续底图", kind:"rectangle", start:"0", end:"80", mode:"frames", x:0, y:0, width:1, height:1,
            color:"#FF000000", text:"", fontFamily:"", fontSize:.08, bold:false, alignment:"center"}))
        verify(projectController.changeEditSequenceTrack(snapshot(), snapshot().sequence.graphicTracks[1].id, "其他范围", false, 0))
        appWindow = main.createObject(null); verify(appWindow !== null); appWindow.requestActivate(); tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        sequencePreviewController.cancel(); tryCompare(sequencePreviewController, "busy", false, 15000); sequencePreviewController.reset()
        sequenceSourceController.cancel(); tryCompare(sequenceSourceController, "busy", false, 15000)
        if (appWindow) appWindow.destroy(); appWindow = null
        projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 5000); verify(projectController.closeProject())
    }
    function field(d, name) { var item = control(d.contentItem, name); verify(item !== null, name); return item }
    function editor() {
        var m = findChild(appWindow, "sequenceManagerDialog"); m.showManager(version); tryCompare(m, "opened", true)
        control(m.contentItem, "openSequenceFineEdit").clicked(); var d = findChild(m, "sequenceFineEditDialog")
        tryCompare(d, "opened", true); verify(d.report.ready, d.localError); return d
    }
    function setup(d, operation, delta) {
        field(d, "sequenceFineEditClip").currentIndex = d.report.items.findIndex(function(item) { return item.id === middleId }); d.chooseClip()
        field(d, "sequenceFineEditOperation").currentIndex = operation; field(d, "sequenceFineEditDelta").text = delta
    }
    function apply(d) {
        field(d, "previewSequenceFineEdit").clicked(); verify(d.impact.ready && d.impact.canApply, d.localError)
        field(d, "confirmSequenceFineEdit").checked = true; field(d, "applySequenceFineEdit").clicked(); verify(!d.stale, d.localError)
    }
    function test_rollSlideTimecodeUndoAndPixels() {
        var original = JSON.stringify(snapshot().sequence.graphicTracks), copy = projectController.copyEditSequence(snapshot(), "独立版")
        var independent = JSON.stringify(projectController.editSequenceSnapshot(copy).sequence)
        var d = editor(); setup(d, 2, "00:00:00:03"); field(d, "sequenceFineEditMode").currentIndex = 1
        field(d, "previewSequenceFineEdit").clicked(); verify(d.impact.ready, d.localError)
        compare(JSON.stringify(snapshot().sequence.graphicTracks), original)
        field(d, "confirmSequenceFineEdit").checked = true; field(d, "sequenceFineEditDelta").text = "00:00:00:04"
        verify(!d.impact.ready && !field(d, "confirmSequenceFineEdit").checked)
        field(d, "sequenceFineEditDelta").text = "00:00:00:03"; apply(d)
        compare(snapshot().sequence.graphicTracks[1].clips.length, 1)
        verify(projectController.undoEditSequence(snapshot())); compare(JSON.stringify(snapshot().sequence.graphicTracks), original)
        d.refresh(); setup(d, 4, "3"); apply(d); d.close()
        compare(JSON.stringify(projectController.editSequenceSnapshot(copy).sequence), independent)
        var p = findChild(appWindow, "sequencePreviewDialog"); p.showPreview(snapshot(), 0); tryCompare(p, "opened", true)
        control(p.footer, "startSequencePreview").clicked(); tryCompare(sequencePreviewController, "status", "playing", 30000)
        sequencePreviewController.pause(true); tryCompare(sequencePreviewController, "status", "paused", 5000)
        var picture = control(p.contentItem, "sequencePreviewImage")
        function pixel() { var point = picture.mapToItem(appWindow.contentItem, picture.width / 2, picture.height / 2); return accessibilityTestProbe.windowPixel(appWindow, point.x, point.y) }
        for (var frame of [22, 23, 42, 43]) {
            verify(sequencePreviewController.seekFrame(frame)); tryCompare(sequencePreviewController, "positionFrame", frame, 5000)
            var channel = frame < 23 ? "blue" : frame < 43 ? "red" : "green"
            tryVerify(function() { var c = pixel(); return c.valid && c[channel] >= 250 && (channel === "red" ? c.blue <= 3 : c.red <= 3) }, 5000)
        }
        control(p.footer, "stopSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 15000); p.close()
        verify(projectController.undoEditSequence(snapshot())); compare(JSON.stringify(snapshot().sequence.graphicTracks), original)
    }
    function test_rippleDeleteScopeConfirmationAndHistory() {
        var d = editor(); setup(d, 6, "0"); var scope = field(d, "sequenceFineEditScope")
        tryCompare(scope, "visible", true); waitForRendering(appWindow.contentItem); scope.forceActiveFocus(); tryCompare(scope, "activeFocus", true)
        scope.currentIndex = scope.model.findIndex(function(item) { return item.id === snapshot().sequence.graphicTracks[1].id }); verify(scope.currentIndex >= 0)
        keyClick(Qt.Key_Space); compare(d.rippleIds.length, 1)
        var before = JSON.stringify(snapshot().sequence.graphicTracks); apply(d)
        compare(snapshot().sequence.graphicTracks[0].clips.length, 2); compare(snapshot().sequence.graphicTracks[1].clips.length, 2)
        verify(projectController.undoEditSequence(snapshot())); compare(JSON.stringify(snapshot().sequence.graphicTracks), before)
        verify(projectController.redoEditSequence(snapshot())); d.close()
        var saved = JSON.stringify(snapshot().sequence), path = projectController.currentProjectPath
        verify(projectController.closeProject() && projectController.openProject(path)); compare(JSON.stringify(snapshot().sequence), saved)
    }
    function test_invalidLockStaleAndKeyboard() {
        var d = editor(); setup(d, 3, "5"); field(d, "previewSequenceFineEdit").clicked(); verify(!d.impact.ready && d.localError.length > 0)
        setup(d, 2, "00:00:00;05"); field(d, "sequenceFineEditMode").currentIndex = 2
        field(d, "previewSequenceFineEdit").clicked(); verify(!d.impact.ready && d.localError.length > 0)
        setup(d, 2, "5"); field(d, "previewSequenceFineEdit").clicked(); verify(d.impact.ready, d.localError)
        verify(d.impact.changes.some(function(change) { return change.before.indexOf("第 40 帧") >= 0 && change.after.indexOf("第 45 帧") >= 0 }), "预览必须显示完整帧位置")
        verify(!d.impact.changes.some(function(change) { return change.field.indexOf("分子") >= 0 || change.field.indexOf("分母") >= 0 }), "精确时间不应拆成无单位的内部字段")
        for (var name of ["sequenceFineEditOperation", "sequenceFineEditClip", "sequenceFineEditEdge", "sequenceFineEditMode", "sequenceFineEditDelta", "sequenceFineEditDifferences", "confirmSequenceFineEdit"]) {
            var item = field(d, name); item.forceActiveFocus(); tryCompare(item, "activeFocus", true)
            verify(accessibilityTestProbe.accessibleState(item).name.length > 0, name)
            tryVerify(function() { var point = item.mapToItem(d.contentItem, 0, 0); return point.y >= -1 && point.y + item.height <= d.contentItem.height + 1 }, 3000)
        }
        waitForRendering(appWindow.contentItem)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".sequence-fine-edit.png").saved)
        var next = snapshot().sequence.graphicTracks[0].clips[2].id
        verify(projectController.setEditSequenceLocked(snapshot(), next, true)); verify(d.stale && !d.impact.ready)
        d.applyEdit(); verify(d.localError.length > 0); d.refresh(); setup(d, 2, "5")
        field(d, "previewSequenceFineEdit").clicked(); verify(!d.impact.ready && d.localError.length > 0)
        findChild(appWindow, "sequenceManagerDialog").close(); tryCompare(d, "visible", false)
        d = editor(); verify(projectController.createEpisode("下一集")); tryCompare(d, "visible", false)
    }
    function test_realSourceSlipPersistAndWorker() {
        verify(sequenceProbeAvailable && sequencePlaybackAvailable)
        for (var t of snapshot().sequence.graphicTracks) verify(projectController.changeEditSequenceTrack(snapshot(), t.id, t.name, false, 0))
        verify(projectController.createScene()); verify(projectController.createShot(projectController.scenes[0].id)); var shot = projectController.shots[0].id
        verify(projectController.importShotMediaAsset(shot, "video", localRec709VideoFixture, "video_candidate"))
        var s = snapshot(), choice = sequenceSourceController.choices(s, "video")[0]
        verify(sequenceSourceController.add(s, s.sequence.videoTracks[0].id, choice.key, 0, 0))
        tryCompare(sequenceSourceController, "busy", false, 15000); compare(sequenceSourceController.status, "completed", sequenceSourceController.message)
        middleId = snapshot().sequence.videoTracks[0].clips[0].id
        verify(projectController.changeEditSequenceClip(snapshot(), middleId, {sourceIn:5, sourceOut:15, start:0}))
        var d = editor(); setup(d, 3, "3"); apply(d); d.close()
        verify(snapshot().sequence.videoTracks[0].clips[0].window.sourceHandles)
        var saved = JSON.stringify(snapshot().sequence), path = projectController.currentProjectPath
        verify(projectController.closeProject() && projectController.openProject(path)); compare(JSON.stringify(snapshot().sequence), saved)
        var p = findChild(appWindow, "sequencePreviewDialog"); p.showPreview(snapshot(), 0); tryCompare(p, "opened", true)
        control(p.footer, "startSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 30000)
        compare(sequencePreviewController.status, "completed", sequencePreviewController.message); p.close()
    }
}
