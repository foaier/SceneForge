import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "SequenceCutWorkflow"
    when: windowShown
    property var appWindow: null
    property string version: ""
    SignalSpy { id: managerClosed; signalName: "closed" }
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
        verify(projectController.setLibraryRoot(documentExportDirectory + "/cut-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("拆分拼接", "", "series"))
        version = projectController.createEditSequence(projectController.editSequenceSnapshot(), "当前剪辑", "中文", 25, 1, 320, 180)
        verify(version.length > 0)
        verify(projectController.addEditSequenceTrack(snapshot(), "graphic", "测试画面"))
        verify(projectController.saveEditSequenceGraphic(snapshot(), snapshot().sequence.graphicTracks[0].id, "", {
            name:"色卡 <原件不改>", kind:"rectangle", start:"0", end:"100", mode:"frames", x:0, y:0, width:1, height:1,
            color:"#FF0000FF", text:"", fontFamily:"", fontSize:.08, bold:false, alignment:"center"}))
        appWindow = main.createObject(null); verify(appWindow !== null)
        verify(waitForRendering(appWindow.contentItem))
        // Windows 原生窗口显露后再限时请求前置，避免仅一次激活请求丢在切窗期间。
        tryVerify(function() {
            if (!appWindow.active) { appWindow.raise(); appWindow.requestActivate() }
            return appWindow.active
        }, 5000, "拆分拼接测试窗口未能激活")
    }
    function cleanup() {
        sequencePreviewController.cancel(); tryCompare(sequencePreviewController, "busy", false, 15000); sequencePreviewController.reset()
        sequenceSourceController.cancel(); tryCompare(sequenceSourceController, "busy", false, 15000)
        if (appWindow) appWindow.destroy()
        appWindow = null
        projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }
    function editor() {
        var m = findChild(appWindow, "sequenceManagerDialog"); m.showManager(version); tryCompare(m, "opened", true)
        control(m.contentItem, "openSequenceCut").clicked()
        var d = findChild(m, "sequenceCutDialog"); tryCompare(d, "opened", true); verify(d.report.ready, d.localError); return d
    }
    function field(d, name) { var item = control(d.contentItem, name); verify(item !== null, name); return item }
    function apply(d) {
        field(d, "previewSequenceCut").clicked(); verify(d.impact.ready && d.impact.canApply, d.localError)
        field(d, "confirmSequenceCut").checked = true; field(d, "applySequenceCut").clicked(); verify(!d.stale, d.localError)
    }
    function test_confirmSplitMergeAndUndo() {
        var before = JSON.stringify(snapshot().sequence.graphicTracks), firstId = snapshot().sequence.graphicTracks[0].clips[0].id
        var d = editor()
        field(d, "sequenceCutPosition").text = "31"; field(d, "previewSequenceCut").clicked()
        verify(d.impact.ready && d.impact.canApply, d.localError)
        compare(JSON.stringify(snapshot().sequence.graphicTracks), before)
        verify(!field(d, "applySequenceCut").enabled)
        field(d, "confirmSequenceCut").checked = true; field(d, "sequenceCutPosition").text = "32"
        verify(!d.impact.ready && !field(d, "confirmSequenceCut").checked && !field(d, "applySequenceCut").enabled)
        field(d, "sequenceCutPosition").text = "31"; apply(d)
        var clips = snapshot().sequence.graphicTracks[0].clips
        compare(clips.length, 2); compare(clips[0].id, firstId); compare(clips[0].end.numerator, "31"); compare(clips[0].end.denominator, "25")
        compare(clips[1].start.numerator, "31"); compare(clips[1].end.numerator, "4")
        field(d, "sequenceCutAction").currentIndex = 2; field(d, "sequenceCutSecond").currentIndex = 0; apply(d)
        compare(JSON.stringify(snapshot().sequence.graphicTracks), before)
        d.close(); verify(projectController.undoEditSequence(snapshot())); compare(snapshot().sequence.graphicTracks[0].clips.length, 2)
        verify(projectController.redoEditSequence(snapshot())); compare(JSON.stringify(snapshot().sequence.graphicTracks), before)
    }
    function test_lockedStaleAndSmallWindow() {
        var d = editor(); field(d, "sequenceCutPosition").text = "50"; field(d, "previewSequenceCut").clicked()
        verify(d.impact.ready, d.localError)
        for (var name of ["sequenceCutAction", "sequenceCutFirst", "sequenceCutPosition", "previewSequenceCut", "sequenceCutDifferences", "confirmSequenceCut"]) {
            var item = field(d, name); item.forceActiveFocus(); tryCompare(item, "activeFocus", true)
            verify(accessibilityTestProbe.accessibleState(item).name.length > 0, name)
            tryVerify(function() { var p = item.mapToItem(d.contentItem, 0, 0); return p.y >= -1 && p.y + item.height <= d.contentItem.height + 1 }, 3000)
        }
        var differences = field(d, "sequenceCutDifferences"); differences.forceActiveFocus(); differences.currentIndex = 0; keyClick(Qt.Key_Down)
        compare(differences.currentIndex, 1); waitForRendering(appWindow.contentItem)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".sequence-cut.png").saved)
        verify(projectController.setEditSequenceLocked(snapshot(), snapshot().sequence.graphicTracks[0].id, true))
        verify(d.stale && !d.impact.ready && !field(d, "applySequenceCut").enabled)
        d.applyCut(); verify(d.localError.length > 0); d.refresh(); verify(!d.stale && d.selected.locked)
        field(d, "previewSequenceCut").clicked(); verify(!d.impact.ready && d.localError.length > 0)
        compare(snapshot().sequence.graphicTracks[0].clips.length, 1)
        verify(projectController.createEpisode("另一集")); tryCompare(d, "visible", false)
    }
    function test_audioVideoWindowsThroughWorkerAndReopen() {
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
        var d = editor()
        for (var kind of ["video", "audio"]) {
            var index = d.report.items.findIndex(function(item) { return item.kind === kind })
            verify(index >= 0); field(d, "sequenceCutFirst").currentIndex = index; d.chooseFirst()
            field(d, "sequenceCutPosition").text = kind === "video" ? "7" : "1001"; apply(d)
        }
        compare(snapshot().sequence.videoTracks[0].clips.length, 2); compare(snapshot().sequence.audioTracks[0].clips.length, 2)
        var after = JSON.stringify(snapshot().sequence), path = projectController.currentProjectPath
        // 先等待旧管理窗口完成退出；其 onClosed 会取消并关闭子预览。
        var manager = findChild(appWindow, "sequenceManagerDialog")
        managerClosed.target = manager; managerClosed.clear()
        d.close(); verify(projectController.closeProject())
        tryCompare(managerClosed, "count", 1, 5000)
        verify(projectController.openProject(path))
        compare(JSON.stringify(snapshot().sequence), after)
        manager.showManager(version); tryCompare(manager, "opened", true)
        var p = findChild(appWindow, "sequencePreviewDialog"); p.showPreview(snapshot(), 0); tryCompare(p, "opened", true)
        verify(p.previewPlan.ready, p.previewPlan.error)
        control(p.footer, "startSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 30000)
        compare(sequencePreviewController.status, "completed", sequencePreviewController.message); p.close()
    }
}
