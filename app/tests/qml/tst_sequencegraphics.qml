import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "SequenceGraphicsWorkflow"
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
        verify(projectController.setLibraryRoot(documentExportDirectory + "/graphics-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("标题与图形", "", "series"))
        version = projectController.createEditSequence(projectController.editSequenceSnapshot(), "片头", "中文", 25, 1, 320, 180)
        verify(version.length > 0)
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
    function manager() {
        var d = findChild(appWindow, "sequenceManagerDialog"); d.showManager(version); tryCompare(d, "opened", true); return d
    }
    function editor(m) {
        control(m.contentItem, "openSequenceGraphics").clicked()
        var d = findChild(appWindow, "sequenceGraphicsDialog"); tryCompare(d, "opened", true); verify(d.report.ready, d.localError); return d
    }
    function field(d, name) { var item = control(d.contentItem, name); verify(item !== null, name); return item }
    function save(d) { control(d.footer, "saveSequenceGraphic").clicked(); compare(d.localError, ""); verify(!d.stale) }
    function addRectangle(d) {
        field(d, "addGraphicTrack").clicked(); compare(d.report.tracks.length, 1)
        field(d, "graphicKind").currentIndex = 1
        field(d, "graphicFirst").text = "0"; field(d, "graphicEnd").text = "100"
        field(d, "graphicX").text = "0"; field(d, "graphicY").text = "0"
        field(d, "graphicWidth").text = "1"; field(d, "graphicHeight").text = "1"
        field(d, "graphicColor").text = "#FFFF0000"; save(d)
        compare(snapshot().sequence.graphicTracks[0].clips.length, 1)
    }
    function test_editOrganizeUndoAndStaleWindow() {
        var m = manager(), d = editor(m); addRectangle(d)
        var clip = snapshot().sequence.graphicTracks[0].clips[0].id
        field(d, "graphicName").text = "尚未保存的草稿"
        field(d, "graphicTrackVisible").checked = false; field(d, "saveGraphicTrack").clicked()
        compare(snapshot().sequence.graphicTracks[0].visible, false)
        compare(field(d, "graphicName").text, "尚未保存的草稿"); compare(d.clipId, clip)
        field(d, "graphicTrackVisible").checked = true; field(d, "saveGraphicTrack").clicked()
        field(d, "graphicPositionMode").currentIndex = 1; field(d, "graphicPositionMode").activated(1)
        compare(field(d, "graphicEnd").text, "00:00:04:00")
        field(d, "graphicPositionMode").currentIndex = 2; field(d, "graphicPositionMode").activated(2)
        compare(d.positionMode, "ndf"); verify(d.localError.length > 0)
        field(d, "graphicPositionMode").currentIndex = 0; field(d, "graphicPositionMode").activated(0)
        save(d); compare(snapshot().sequence.graphicTracks[0].clips[0].name, "尚未保存的草稿")
        control(d.footer, "removeSequenceGraphic").clicked()
        var removal = findChild(appWindow, "removeSequenceGraphicDialog"); tryCompare(removal, "opened", true)
        keyClick(Qt.Key_Escape); tryCompare(removal, "visible", false); compare(snapshot().sequence.graphicTracks[0].clips.length, 1)
        control(d.footer, "removeSequenceGraphic").clicked(); tryCompare(removal, "opened", true)
        control(removal.footer, "confirmRemoveSequenceGraphic").clicked(); compare(snapshot().sequence.graphicTracks[0].clips.length, 0)
        d.close(); control(m.contentItem, "undoSequence").clicked(); compare(snapshot().sequence.graphicTracks[0].clips[0].id, clip)
        d = editor(m); appWindow.width = 800; appWindow.height = 620
        for (var name of ["graphicTrackChoice", "graphicName", "graphicKind", "graphicFirst", "graphicColor", "graphicText", "graphicFont"]) {
            var item = field(d, name); verify(accessibilityTestProbe.accessibleState(item).name.length > 0, name)
            item.forceActiveFocus(); tryCompare(item, "activeFocus", true)
            tryVerify(function() { var point = item.mapToItem(d.contentItem, 0, 0); return point.y >= -1 && point.y + item.height <= d.contentItem.height + 1 }, 3000)
        }
        waitForRendering(appWindow.contentItem)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".sequence-graphics-editor.png").saved)
        verify(projectController.renameEditSequence(snapshot(), "其他窗口修改")); verify(d.stale)
        verify(!control(d.footer, "saveSequenceGraphic").enabled)
        d.showGraphics(d.baseline); verify(!d.report.ready); verify(d.stale)
    }
    function startPreview(m) {
        control(m.contentItem, "openSequencePreview").clicked()
        var d = findChild(appWindow, "sequencePreviewDialog"); tryCompare(d, "opened", true)
        verify(d.previewPlan.ready, d.previewPlan.error)
        control(d.footer, "startSequencePreview").clicked()
        tryCompare(sequencePreviewController, "status", "playing", 30000)
        sequencePreviewController.pause(true); tryCompare(sequencePreviewController, "status", "paused", 5000)
        verify(sequencePreviewController.seekFrame(0)); tryCompare(sequencePreviewController, "positionFrame", 0, 5000)
        return d
    }
    function pixel(d) {
        var picture = control(d.contentItem, "sequencePreviewImage")
        var point = picture.mapToItem(appWindow.contentItem, picture.width / 2, picture.height / 2)
        return accessibilityTestProbe.windowPixel(appWindow, point.x, point.y)
    }
    function stopPreview(d) {
        control(d.footer, "stopSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 15000)
        d.close(); tryCompare(d, "visible", false)
    }
    function test_graphicsOnlyActualWorkerPreviewAndHiddenTrack() {
        verify(sequencePlaybackAvailable, "本机缺少实际预览工作进程")
        var m = manager(), d = editor(m); addRectangle(d); d.close()
        var p = startPreview(m)
        tryVerify(function() { var c = pixel(p); return c.valid && c.red >= 250 && c.green <= 3 && c.blue <= 3 }, 5000)
        waitForRendering(appWindow.contentItem)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".sequence-graphics-preview.png").saved)
        stopPreview(p); d = editor(m)
        field(d, "graphicTrackVisible").checked = false; field(d, "saveGraphicTrack").clicked(); d.close()
        p = startPreview(m)
        tryVerify(function() { var c = pixel(p); return c.valid && c.red <= 3 && c.green <= 3 && c.blue <= 3 }, 5000)
        stopPreview(p)
    }
    function importImage() {
        verify(projectController.createScene())
        verify(projectController.createVisualReference(projectController.scenes[0].id))
        var ref = projectController.visualReferences[0].id
        verify(projectController.importVisualImage(projectController.visualReferenceSnapshot(ref), visualImageFixture, {}), projectController.errorMessage)
        return ref
    }
    function test_imageSelectionExactOriginAndActualWorker() {
        verify(sequencePlaybackAvailable)
        var ref = importImage(), m = manager(), d = editor(m); addRectangle(d)
        field(d, "graphicKind").currentIndex = 3
        compare(field(d, "graphicImageChoice").currentIndex, -1)
        control(d.footer, "saveSequenceGraphic").clicked(); verify(d.localError.length > 0)
        compare(snapshot().sequence.graphicTracks[0].clips[0].kind, "rectangle")
        field(d, "graphicImageChoice").currentIndex = 0; field(d, "graphicImageChoice").activated(0)
        field(d, "graphicImageAssumeSrgb").checked = true; field(d, "graphicImageOpacity").text = "0.5"; save(d)
        var image = snapshot().sequence.graphicTracks[0].clips[0].image
        compare(image.referenceId, ref); compare(image.opacity, 0.5); verify(image.allowUntaggedSRgb)
        for (var name of ["graphicImageChoice", "graphicImageAssumeSrgb", "graphicImageOpacity"]) {
            var item = field(d, name); verify(accessibilityTestProbe.accessibleState(item).name.length > 0)
            item.forceActiveFocus(); tryCompare(item, "activeFocus", true)
            tryVerify(function() { var point = item.mapToItem(d.contentItem, 0, 0); return point.y >= -1 && point.y + item.height <= d.contentItem.height + 1 }, 3000)
        }
        waitForRendering(appWindow.contentItem)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".sequence-image-editor.png").saved)
        d.close(); var p = startPreview(m)
        tryVerify(function() { var c = pixel(p); return c.valid && Math.abs(c.red - 98) < 3 && Math.abs(c.green - 77) < 3 && Math.abs(c.blue - 44) < 3 }, 5000)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".sequence-image-preview.png").saved)
        stopPreview(p); d = editor(m); d.loadGraphic(snapshot().sequence.graphicTracks[0].clips[0].id)
        field(d, "graphicInspectOrigin").clicked()
        var origins = findChild(appWindow, "sequenceOriginsDialog"); tryCompare(origins, "opened", true)
        var entry = origins.report.entries.find(function(item) { return item.kind === "visual" })
        verify(entry && entry.available); compare(entry.id, ref); compare(entry.parentId, image.assetId)
        var target = projectController.resolveEditSequenceOrigin(snapshot(), origins.contentId, entry.key)
        verify(target.ready); origins.close(); m.close()
        appWindow.openSequenceOrigin(target, {root:projectController.currentProjectPath, projectId:projectController.currentProjectId,
            episodeId:projectController.currentEpisodeId, versionId:version, contentId:origins.contentId})
        var visual = findChild(appWindow, "visualAssetsDialog"); tryCompare(visual, "opened", true)
        compare(visual.referenceId, ref); compare(visual.selectedId, image.assetId)
        visual.close()
    }
    function test_groupedImageDisclosesIndependentVersions() {
        importImage(); var m = manager(), d = editor(m); addRectangle(d)
        field(d, "graphicKind").currentIndex = 3
        field(d, "graphicImageChoice").currentIndex = 0; field(d, "graphicImageChoice").activated(0)
        field(d, "graphicImageAssumeSrgb").checked = true; save(d); d.close()
        var id = snapshot().sequence.graphicTracks[0].clips[0].id
        verify(projectController.saveEditSequenceGroup(snapshot(), "", {name:"图片单元 <原件>", kind:"custom", sourceId:"", memberIds:[id]}, true))
        var copy = projectController.copyEditSequence(snapshot(), "图片独立副本"); verify(copy.length > 0)
        var before = JSON.stringify(projectController.editSequenceSnapshot(copy).sequence)
        m.refresh(version); d = editor(m); d.loadGraphic(id)
        for (var name of ["graphicGroupImpact", "graphicTrackImpact"]) {
            var label = field(d, name); verify(label.visible)
            verify(label.text.indexOf("片头") >= 0); verify(label.text.indexOf("图片独立副本") >= 0)
            verify(label.text.indexOf("图片单元 <原件>") >= 0); compare(label.textFormat, Text.PlainText)
        }
        field(d, "graphicImageOpacity").text = "0.4"; save(d)
        compare(snapshot().sequence.graphicTracks[0].clips[0].image.opacity, 0.4)
        compare(JSON.stringify(projectController.editSequenceSnapshot(copy).sequence), before)
        verify(field(d, "graphicGroupImpact").text.indexOf("图片独立副本") >= 0)
        field(d, "graphicTrackVisible").checked = false; field(d, "saveGraphicTrack").clicked()
        compare(snapshot().sequence.graphicTracks[0].visible, false)
        compare(JSON.stringify(projectController.editSequenceSnapshot(copy).sequence), before)
        d.loadGraphic(""); verify(!field(d, "graphicGroupImpact").visible)
        verify(field(d, "graphicTrackImpact").visible)
    }
    function test_imageUnknownColorRequiresExplicitDecision() {
        importImage(); var m = manager(), d = editor(m); addRectangle(d)
        field(d, "graphicKind").currentIndex = 3; field(d, "graphicImageChoice").currentIndex = 0; field(d, "graphicImageChoice").activated(0)
        verify(!field(d, "graphicImageAssumeSrgb").checked); save(d); d.close()
        control(m.contentItem, "openSequencePreview").clicked()
        var p = findChild(appWindow, "sequencePreviewDialog"); tryCompare(p, "opened", true)
        control(p.footer, "startSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 30000)
        compare(sequencePreviewController.status, "failed"); verify(sequencePreviewController.message.indexOf("sRGB") >= 0, sequencePreviewController.message)
        p.close(); d = editor(m); d.loadGraphic(snapshot().sequence.graphicTracks[0].clips[0].id)
        field(d, "graphicImageAssumeSrgb").checked = true; save(d); d.close()
        p = startPreview(m); tryVerify(function() { return pixel(p).red > 190 }, 5000); stopPreview(p)
    }
    function test_textWorkerAndMissingFont() {
        verify(sequencePlaybackAvailable)
        var m = manager(), d = editor(m); field(d, "addGraphicTrack").clicked()
        field(d, "graphicText").text = "SceneForge 标题 <plain>"; field(d, "graphicEnd").text = "100"
        field(d, "graphicHeight").text = ".7"; field(d, "graphicWidth").text = "1"; field(d, "graphicX").text = "0"
        field(d, "graphicFontSize").text = ".15"; save(d); d.close()
        var p = startPreview(m)
        waitForRendering(appWindow.contentItem)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".sequence-title-preview.png").saved)
        stopPreview(p)
        var s = snapshot(), track = s.sequence.graphicTracks[0], clip = track.clips[0]
        verify(projectController.saveEditSequenceGraphic(s, track.id, clip.id, {name:clip.name, kind:"text", start:"0", end:"100", mode:"frames",
            x:clip.x, y:clip.y, width:clip.width, height:clip.height, color:clip.color, text:clip.text,
            fontFamily:"SceneForge-Missing-Font-12345", fontSize:clip.fontSize, bold:clip.bold, alignment:clip.alignment}))
        m.refresh(); control(m.contentItem, "openSequencePreview").clicked(); tryCompare(p, "opened", true)
        control(p.footer, "startSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 30000)
        compare(sequencePreviewController.status, "failed"); verify(sequencePreviewController.message.indexOf("SceneForge-Missing-Font-12345") >= 0, sequencePreviewController.message)
    }
}
