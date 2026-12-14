import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "SequenceMulticamWorkflow"
    when: windowShown
    property var appWindow: null
    property string version: ""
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
        verify(projectController.setLibraryRoot(documentExportDirectory + "/multicam-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("多机位", "", "series")); verify(projectController.createScene())
        verify(projectController.createShot(projectController.scenes[0].id))
        version = projectController.createEditSequence(projectController.editSequenceSnapshot(), "剪辑", "中文", 25, 1, 320, 180)
        verify(version.length > 0)
        appWindow = main.createObject(null); verify(appWindow !== null); appWindow.requestActivate(); tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        sequencePreviewController.cancel(); tryCompare(sequencePreviewController, "busy", false, 15000); sequencePreviewController.reset()
        sequencePreviewController.setLoop(false)
        sequenceSourceController.cancel(); tryCompare(sequenceSourceController, "busy", false, 15000); sequenceSourceController.clearReview()
        if (appWindow) appWindow.destroy()
        appWindow = null; projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }
    function editor() {
        var manager = findChild(appWindow, "sequenceManagerDialog"); manager.showManager(version); tryCompare(manager, "opened", true)
        control(manager.contentItem, "openSequenceMulticam").clicked()
        var d = findChild(appWindow, "sequenceMulticamDialog"); tryCompare(d, "opened", true); verify(d.report.ready, d.localError); return d
    }
    function sources(distinct) {
        verify(sequenceProbeAvailable, "实际探测组件缺失")
        if (!distinct) verify(projectController.importShotMediaAsset(projectController.shots[0].id, "video", localRec709VideoFixture, "video_reference"))
        verify(projectController.importShotMediaAsset(projectController.shots[0].id, "audio", localWaveFixture, "audio_other"))
        var members = []
        // 选段模型复用同一原件；实际预览使用五个不同的明亮动态图案，混合帧率由核心专项独立核对。
        for (var i = 0; i < 5; ++i) {
            if (distinct) verify(projectController.importShotMediaAsset(projectController.shots[0].id, "video", localMulticamVideoFixtures[i], "video_reference"))
            var tracks = snapshot().sequence.videoTracks
            if (i >= tracks.length) verify(projectController.addEditSequenceTrack(snapshot(), "video", "机位"+(i+1)))
            var track = snapshot().sequence.videoTracks[i].id
            verify(sequenceSourceController.add(snapshot(), track, sequenceSourceController.choices(snapshot(), "video")[distinct ? i : 0].key, 0, 0))
            tryCompare(sequenceSourceController, "busy", false, 15000); compare(sequenceSourceController.status, "completed", sequenceSourceController.message)
            members.push(snapshot().sequence.videoTracks[i].clips[0].id)
        }
        var audioTrack = snapshot().sequence.audioTracks[0].id
        verify(sequenceSourceController.add(snapshot(), audioTrack, sequenceSourceController.choices(snapshot(), "audio")[0].key, 0, 0))
        tryCompare(sequenceSourceController, "busy", false, 15000); compare(sequenceSourceController.status, "completed", sequenceSourceController.message)
        var audio = snapshot().sequence.audioTracks[0].clips[0].id; members.push(audio)
        var baseline = snapshot(), values = {operation:"create",groupId:"",name:"已核对",referenceId:audio,memberIds:members}
        var result = projectController.previewEditSequenceSynchronization(baseline, values); verify(result.ready, result.error)
        verify(projectController.applyEditSequenceSynchronization(baseline, values, result.confirmation), projectController.errorMessage)
    }
    function apply(d) {
        field(d, "previewMulticam").clicked(); verify(d.impact.ready && d.impact.canApply, d.localError)
        field(d, "confirmMulticam").checked = true; field(d, "applyMulticam").clicked(); verify(!d.stale, d.localError)
    }
    function create(d) {
        compare(d.cameras.length, 5); compare(d.sounds.length, 1)
        var list = field(d, "multicamCameras"); list.forceActiveFocus(); tryCompare(list, "activeFocus", true)
        for (var i = 0; i < 5; ++i) { list.currentIndex = i; keyClick(Qt.Key_Space) }
        compare(d.selectedIds.length, 5); field(d, "multicamName").text = "五机位 <原始>"; apply(d)
        compare(snapshot().sequence.multicamGroups.length, 1); compare(d.action, "select")
    }
    function test_createSelectHistoryAndFocus() {
        sources(); var original = JSON.stringify(snapshot().sequence), d = editor()
        d.choose(d.cameras[0].id, true); field(d, "previewMulticam").clicked(); verify(!d.impact.ready)
        compare(JSON.stringify(snapshot().sequence), original); d.choose(d.cameras[0].id, false); create(d)
        var originalCameras = JSON.stringify(snapshot().sequence.videoTracks.slice(0,5)), audio = JSON.stringify(snapshot().sequence.audioTracks)
        var camera = field(d, "multicamCamera"); camera.forceActiveFocus(); tryCompare(camera, "activeFocus", true)
        keyClick(Qt.Key_End); compare(d.cameraId, d.selectable[4].id)
        field(d, "multicamFirst").text = "4"; field(d, "multicamEnd").text = "14"
        field(d, "previewMulticam").clicked(); verify(d.impact.ready, d.localError); field(d, "confirmMulticam").checked = true
        field(d, "multicamEnd").text = "15"; verify(!d.impact.ready && !field(d, "confirmMulticam").checked)
        field(d, "previewMulticam").clicked(); verify(d.impact.ready, d.localError)
        for (var name of ["multicamOperation", "multicamGroup", "multicamCamera", "multicamFirst", "multicamEnd", "multicamStates", "multicamChanges", "confirmMulticam"]) {
            var item = field(d, name); item.forceActiveFocus(); tryCompare(item, "activeFocus", true)
            verify(accessibilityTestProbe.accessibleState(item).name.length > 0, name)
            tryVerify(function() { var point = item.mapToItem(d.contentItem, 0, 0); return point.y >= -1 && point.y + item.height <= d.contentItem.height + 1 }, 3000, name)
        }
        waitForRendering(appWindow.contentItem)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".sequence-multicam.png").saved)
        apply(d); compare(snapshot().sequence.videoTracks[5].clips.length, 3)
        compare(JSON.stringify(snapshot().sequence.videoTracks.slice(0,5)), originalCameras); compare(JSON.stringify(snapshot().sequence.audioTracks), audio)
        verify(d.group.output.every(function(item) { return item.status === "aligned" }))
        verify(projectController.undoEditSequence(snapshot())); verify(d.stale); d.refresh(); compare(snapshot().sequence.videoTracks[5].clips.length, 1)
        verify(projectController.redoEditSequence(snapshot())); d.refresh(); compare(snapshot().sequence.videoTracks[5].clips.length, 3)
        var saved = JSON.stringify(snapshot().sequence), path = projectController.currentProjectPath
        d.close(); verify(projectController.closeProject() && projectController.openProject(path)); compare(JSON.stringify(snapshot().sequence), saved)
    }
    function test_missingLocksAndRemove() {
        sources(); var d = editor(); create(d); var group = snapshot().sequence.multicamGroups[0]
        verify(projectController.setEditSequenceLocked(snapshot(), group.outputTrackId, true)); d.refresh()
        field(d, "multicamFirst").text = "4"; field(d, "multicamEnd").text = "14"
        field(d, "previewMulticam").clicked(); verify(!d.impact.ready && d.localError.length > 0)
        verify(projectController.setEditSequenceLocked(snapshot(), group.outputTrackId, false))
        verify(projectController.removeEditSequenceClip(snapshot(), group.cameraIds[0], true)); d.refresh()
        verify(!d.group.ready && d.group.sources.some(function(item) { return item.status === "missing" }))
        field(d, "previewMulticam").clicked(); verify(!d.impact.ready)
        field(d, "multicamOperation").currentIndex = 3; apply(d)
        verify(!snapshot().sequence.multicamGroups || snapshot().sequence.multicamGroups.length === 0)
        compare(snapshot().sequence.videoTracks[5].clips.length, 1)
        verify(projectController.undoEditSequence(snapshot())); d.refresh(); compare(snapshot().sequence.multicamGroups.length, 1)
        findChild(appWindow, "sequenceManagerDialog").close(); tryCompare(d, "visible", false)
        d = editor(); verify(projectController.createEpisode("下一集")); tryCompare(d, "visible", false)
    }
    function test_emptyAndStale() {
        var d = editor(); compare(d.cameras.length, 0)
        field(d, "previewMulticam").clicked(); verify(!d.impact.ready && d.localError.length > 0)
        verify(projectController.renameEditSequence(snapshot(), "新名称")); verify(d.stale && !field(d, "applyMulticam").enabled)
        d.refresh(); verify(!d.stale); field(d, "multicamOperation").currentIndex = 1
        field(d, "previewMulticam").clicked(); verify(!d.impact.ready)
    }
    function test_simultaneousPreviewNavigationAndSelection() {
        verify(sequencePlaybackAvailable, "实际画面和声音组件缺失")
        sources(true); var d = editor(); create(d)
        var before = JSON.stringify(snapshot()), selected = d.selectedGroupId
        field(d, "previewMulticamSources").clicked()
        var p = findChild(appWindow, "sequencePreviewDialog"); tryCompare(p, "opened", true)
        compare(p.multicamGroupId, selected); verify(p.previewPlan.ready, p.previewPlan.error)
        compare(p.previewPlan.multicam.tiles.length, 6); compare(p.cameraTiles.length, 5)
        field(p, "sequencePreviewFirst").text = "0"; field(p, "sequencePreviewLast").text = "15"; p.inspect()
        var loop = field(p, "loopSequencePreview"); loop.checked = true; loop.toggled()
        control(p.footer, "startSequencePreview").clicked(); tryCompare(sequencePreviewController, "status", "playing", 45000)
        sequencePreviewController.pause(true); tryCompare(sequencePreviewController, "status", "paused")
        verify(sequencePreviewController.seekFrame(4)); tryCompare(sequencePreviewController, "positionFrame", 4, 5000)
        field(p, "multicamMarkIn").clicked(); compare(p.selectionFirst, "4")
        control(p.contentItem, "nextSequenceFrame").clicked(); tryCompare(sequencePreviewController, "positionFrame", 5, 5000)
        control(p.contentItem, "previousSequenceFrame").clicked(); tryCompare(sequencePreviewController, "positionFrame", 4, 5000)
        verify(sequencePreviewController.seekFrame(10)); tryCompare(sequencePreviewController, "positionFrame", 10, 5000)
        field(p, "multicamMarkOut").clicked(); compare(p.selectionEnd, "11")
        var camera = field(p, "multicamPreviewCamera"); camera.forceActiveFocus(); tryCompare(camera, "activeFocus", true)
        keyClick(Qt.Key_End); compare(p.selectedCameraId, d.selectable[4].id)
        verify(!field(p, "returnMulticamSelection").enabled)
        verify(accessibilityTestProbe.accessibleState(camera).name.length > 0)
        var tile = field(p, "multicamTile4"); tile.forceActiveFocus(); tryCompare(tile, "activeFocus", true)
        tryVerify(function() { var point = tile.mapToItem(p.contentItem, 0, 0); return point.y >= -1 && point.y + tile.height <= p.contentItem.height + 1 }, 3000)
        var pictureArea = field(p, "sequencePictureArea"), previewImage = field(p, "sequencePreviewImage")
        tryCompare(previewImage, "status", Image.Ready, 5000)
        var imagePosition = previewImage.mapToItem(pictureArea, 0, 0)
        verify(imagePosition.x >= -1 && imagePosition.y >= -1
            && imagePosition.x + previewImage.width <= pictureArea.width + 1
            && imagePosition.y + previewImage.height <= pictureArea.height + 1, "multicamera image must fit in its viewport")
        for (var tileIndex = 0; tileIndex < 6; ++tileIndex) {
            var gridTile = field(p, "multicamTile" + tileIndex), point = gridTile.mapToItem(pictureArea, 0, 0)
            verify(point.x >= imagePosition.x - 1 && point.y >= imagePosition.y - 1
                && point.x + gridTile.width <= imagePosition.x + previewImage.width + 1
                && point.y + gridTile.height <= imagePosition.y + previewImage.height + 1,
                "multicamera grid cell " + tileIndex + " must be visible inside the decoded frame")
            compare(gridTile.enabled, tileIndex < 5)
        }
        waitForRendering(appWindow.contentItem)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".sequence-multicam-preview.png").saved)
        control(p.footer, "stopSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 15000)
        compare(sequencePreviewController.status, "cancelled"); verify(!sequencePreviewController.frameAvailable)
        loop.checked = false; loop.toggled()
        field(p, "returnMulticamSelection").clicked(); tryCompare(p, "visible", false)
        compare(d.cameraId, d.selectable[4].id); compare(field(d, "multicamFirst").text, "4"); compare(field(d, "multicamEnd").text, "11")
        compare(JSON.stringify(snapshot()), before); verify(!d.impact.ready)
        apply(d); compare(snapshot().sequence.videoTracks[5].clips.length, 3)
        verify(d.group.output.every(function(item) { return item.status === "aligned" }))
        field(d, "previewMulticamSources").clicked(); tryCompare(p, "opened", true)
        field(p, "sequencePreviewFirst").text = "4"; field(p, "sequencePreviewLast").text = "7"; p.inspect()
        control(p.footer, "startSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 45000)
        compare(sequencePreviewController.status, "completed", sequencePreviewController.message)
        compare(sequencePreviewController.report.multicamGroupId, selected); compare(sequencePreviewController.report.playedSamples, 5760)
        verify(projectController.renameEditSequence(snapshot(), "更新后")); verify(p.stale && !sequencePreviewController.frameAvailable)
        p.close(); d.refresh(); field(d, "previewMulticamSources").clicked(); tryCompare(p, "opened", true)
        verify(!p.stale); p.close(); d.close()
        p.showPreview(snapshot()); tryCompare(p, "opened", true); compare(p.multicamGroupId, ""); compare(p.cameraTiles.length, 0)
    }
}
