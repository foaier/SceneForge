import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "SequenceVideoEffectsWorkflow"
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
        verify(projectController.setLibraryRoot(documentExportDirectory + "/video-effects-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("画面效果", "", "series")); verify(projectController.createScene()); verify(projectController.createShot(projectController.scenes[0].id))
        version = projectController.createEditSequence(projectController.editSequenceSnapshot(), "剪辑", "中文", 25, 1, 320, 180); verify(version.length > 0)
        appWindow = main.createObject(null); verify(appWindow !== null); appWindow.requestActivate(); tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        sequenceEffectReferenceController.clear(); tryCompare(sequenceEffectReferenceController, "busy", false, 15000)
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
        control(manager.contentItem, "openSequenceVideoEffects").clicked()
        var dialog = findChild(appWindow, "sequenceVideoEffectsDialog"); tryCompare(dialog, "opened", true); verify(dialog.report.ready, dialog.localError); return dialog
    }
    function apply(d) {
        field(d, "previewSequenceVideoEffects").clicked(); verify(d.impact.ready && d.impact.canApply, d.localError)
        field(d, "confirmSequenceVideoEffects").checked = true; field(d, "applySequenceVideoEffects").clicked(); verify(!d.stale, d.localError)
    }
    function key(d, frame, value) {
        field(d, "sequenceEffectKeyFrame").text = String(frame); field(d, "sequenceEffectKeyValue").text = String(value)
        field(d, "saveSequenceEffectKey").clicked()
    }
    function test_keysPersistenceAndActualPreview() {
        source(); var before = JSON.stringify(snapshot().sequence), d = editor()
        field(d, "sequenceEffectsKind").currentIndex = 2; field(d, "addSequenceVideoEffect").clicked(); compare(d.effects.length, 1)
        key(d, 0, 0); key(d, 20, 1); compare(d.effects[0].parameters.opacity.keys.length, 2)
        field(d, "previewSequenceVideoEffects").clicked(); verify(d.impact.ready, d.localError); compare(JSON.stringify(snapshot().sequence), before)
        field(d, "confirmSequenceVideoEffects").checked = true; key(d, 10, .5)
        verify(!d.impact.ready && !field(d, "confirmSequenceVideoEffects").checked); apply(d)
        compare(snapshot().sequence.videoTracks[0].clips[0].effects[0].parameters.opacity.keys.length, 3)
        control(d.footer, "previewSavedSequenceEffects").clicked()
        var p = findChild(appWindow, "sequencePreviewDialog"); tryCompare(p, "opened", true)
        control(p.footer, "startSequencePreview").clicked(); tryCompare(sequencePreviewController, "status", "playing", 30000)
        sequencePreviewController.pause(true); tryCompare(sequencePreviewController, "status", "paused", 5000)
        var picture = control(p.contentItem, "sequencePreviewImage")
        function pixel() { var point = picture.mapToItem(appWindow.contentItem, picture.width * .25, picture.height * .5); return accessibilityTestProbe.windowPixel(appWindow, point.x, point.y) }
        verify(sequencePreviewController.seekFrame(0)); tryCompare(sequencePreviewController, "positionFrame", 0, 5000)
        tryVerify(function() { var c = pixel(); return c.valid && c.red < 4 && c.green < 4 && c.blue < 4 }, 5000)
        verify(sequencePreviewController.seekFrame(20)); tryCompare(sequencePreviewController, "positionFrame", 20, 5000)
        tryVerify(function() { var c = pixel(); return c.valid && Math.max(c.red, c.green, c.blue) > 80 }, 5000)
        control(p.footer, "stopSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 15000); p.close(); d.close()
        var saved = JSON.stringify(snapshot().sequence), path = projectController.currentProjectPath
        verify(projectController.closeProject() && projectController.openProject(path)); compare(JSON.stringify(snapshot().sequence), saved)
        verify(projectController.undoEditSequence(snapshot())); verify(!(snapshot().sequence.videoTracks[0].clips[0].effects || []).length)
        verify(projectController.redoEditSequence(snapshot())); compare(snapshot().sequence.videoTracks[0].clips[0].effects.length, 1)
    }
    function test_orderToggleRangeAndKeyboard() {
        source(); var d = editor(); field(d, "addSequenceVideoEffect").clicked()
        var parameter = field(d, "sequenceEffectParameter"); parameter.currentIndex = parameter.model.findIndex(function(p) { return p.key === "scaleX" })
        var value = field(d, "sequenceEffectConstant"); value.forceActiveFocus(); tryCompare(value, "activeFocus", true)
        keyClick(Qt.Key_A, Qt.ControlModifier); keyClick(Qt.Key_Minus); keyClick(Qt.Key_1); keyClick(Qt.Key_Tab)
        compare(d.effects[0].parameters.scaleX.value, -1)
        field(d, "sequenceEffectsKind").currentIndex = 1; field(d, "addSequenceVideoEffect").clicked(); compare(d.effects.length, 2)
        field(d, "moveSequenceEffectUp").clicked(); compare(d.effects[0].kind, "crop")
        var toggle = field(d, "sequenceEffectEnabled"); toggle.forceActiveFocus(); tryCompare(toggle, "activeFocus", true)
        keyClick(Qt.Key_Space); compare(d.effects[0].enabled, false)
        d.setField("endFrame", 10000000); field(d, "previewSequenceVideoEffects").clicked(); verify(!d.impact.ready && d.localError.length > 0)
        d.setField("endFrame", d.selectedClip.sourceFrames); apply(d)
        field(d, "sequenceEffectsList").currentIndex = 1
        compare(field(d, "sequenceEffectEnabled").checked, true)
        var name = field(d, "sequenceEffectName"); name.forceActiveFocus(); tryCompare(name, "activeFocus", true); waitForRendering(appWindow.contentItem)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".sequence-video-effects.png").saved)
        keyClick(Qt.Key_Tab); verify(!name.activeFocus)
        field(d, "removeSequenceVideoEffect").clicked(); apply(d); compare(snapshot().sequence.videoTracks[0].clips[0].effects.length, 1)
        verify(projectController.renameEditSequence(snapshot(), "新修订")); verify(d.stale)
        verify(!field(d, "applySequenceVideoEffects").enabled); d.refresh(); verify(!d.stale)
        findChild(appWindow, "sequenceManagerDialog").close(); tryCompare(d, "visible", false)
    }
    function test_gradeAndSynchronizedScopes() {
        source(); var d = editor()
        field(d, "sequenceEffectsKind").currentIndex = 3; field(d, "addSequenceVideoEffect").clicked()
        compare(d.effects[0].kind, "colorGrade"); verify(!field(d, "sequenceEffectMode").visible)
        var parameter = field(d, "sequenceEffectParameter")
        parameter.currentIndex = parameter.model.findIndex(function(p) { return p.key === "exposure" }); verify(parameter.currentIndex >= 0)
        key(d, 0, -2); key(d, 20, 1); apply(d)
        compare(snapshot().sequence.formatVersion, 20)
        control(d.footer, "previewSavedSequenceEffects").clicked()
        var p = findChild(appWindow, "sequencePreviewDialog"); tryCompare(p, "opened", true)
        var toggle = field(p, "enableSequenceScopes"); toggle.forceActiveFocus(); tryCompare(toggle, "activeFocus", true)
        keyClick(Qt.Key_Space); verify(sequencePreviewController.scopes.enabled)
        control(p.footer, "startSequencePreview").clicked(); tryCompare(sequencePreviewController, "status", "playing", 30000)
        sequencePreviewController.pause(true); tryCompare(sequencePreviewController, "status", "paused", 5000)
        verify(sequencePreviewController.seekFrame(0)); tryCompare(sequencePreviewController, "positionFrame", 0, 5000)
        tryCompare(sequencePreviewController.scopes, "ready", true, 5000); compare(sequencePreviewController.scopes.frameNumber, 0)
        var view = field(p, "sequenceScopesView"), plot = field(p, "sequenceScopesPlot"), frame = field(p, "sequenceScopesFrame")
        tryCompare(plot, "status", Image.Ready, 5000); tryCompare(frame, "status", Image.Ready, 5000)
        var firstRevision = sequencePreviewController.scopes.revision, firstSource = plot.source.toString()
        verify(sequencePreviewController.seekFrame(20)); tryCompare(sequencePreviewController, "positionFrame", 20, 5000)
        tryCompare(sequencePreviewController.scopes, "ready", true, 5000); compare(sequencePreviewController.scopes.frameNumber, 20)
        verify(sequencePreviewController.scopes.revision > firstRevision && plot.source.toString() !== firstSource)
        view.forceActiveFocus(); tryCompare(view, "activeFocus", true); keyClick(Qt.Key_Down); compare(view.currentIndex, 1)
        tryCompare(plot, "status", Image.Ready, 5000); verify(plot.source.toString().indexOf("waveform/") >= 0)
        verify(sequencePreviewController.scopes.pixels > 0 && view.Accessible.name.length > 0)
        keyClick(Qt.Key_Tab); tryCompare(plot, "activeFocus", true)
        var stableRevision = sequencePreviewController.scopes.revision
        for (var stable = 0; stable < 6; ++stable) {
            wait(100); compare(sequencePreviewController.scopes.ready, true)
            compare(sequencePreviewController.scopes.revision, stableRevision)
            compare(plot.status, Image.Ready)
        }
        waitForRendering(appWindow.contentItem)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".sequence-color-scopes.png").saved)
        keyClick(Qt.Key_Tab); verify(!plot.activeFocus)
        control(p.footer, "stopSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 15000)
        p.close(); tryCompare(sequencePreviewController.scopes, "ready", false); verify(!sequencePreviewController.scopes.enabled)
        d.close(); verify(projectController.undoEditSequence(snapshot())); verify(!(snapshot().sequence.videoTracks[0].clips[0].effects || []).length)
        verify(projectController.redoEditSequence(snapshot())); compare(snapshot().sequence.videoTracks[0].clips[0].effects[0].kind, "colorGrade")
    }
    function test_maskGeometryKeysAndHistory() {
        source(); var d = editor()
        field(d, "sequenceEffectsKind").currentIndex = 4; field(d, "addSequenceVideoEffect").clicked()
        compare(d.effects[0].kind, "mask"); var m = field(d, "sequenceMaskEditor"); verify(m.sample.ready, m.sample.error)
        field(d, "addSequenceMaskContour").clicked(); compare(d.effects[0].mask.contours.length, 2); compare(m.contourIndex, 1)
        field(d, "saveSequenceMaskKey").clicked(); compare(d.effects[0].mask.keys.length, 1)
        field(d, "sequenceMaskFrame").text = "20"
        var canvas = field(d, "sequenceMaskCanvas"); canvas.forceActiveFocus(); tryCompare(canvas, "activeFocus", true)
        keyClick(Qt.Key_Right, Qt.ShiftModifier)
        compare(d.effects[0].mask.keys.length, 2)
        verify(Math.abs(d.effects[0].mask.keys[1].contours[1].points[0][0] - .251) < 1e-9)
        var saved = JSON.stringify(d.effects[0].mask)
        field(d, "insertSequenceMaskPoint").clicked(); compare(JSON.stringify(d.effects[0].mask), saved); verify(m.error.length > 0)
        field(d, "sequenceMaskFrame").text = "0"; field(d, "sequenceMaskInterpolation").currentIndex = 1; field(d, "saveSequenceMaskKey").clicked()
        field(d, "sequenceMaskFrame").text = "20"; field(d, "insertSequenceMaskPoint").clicked()
        compare(d.effects[0].mask.keys[0].contours[1].points.length, 4)
        compare(d.effects[0].mask.keys[1].contours[1].points.length, 5); verify(m.error.length === 0, m.error)
        field(d, "previewSequenceVideoEffects").clicked(); verify(d.impact.ready, d.localError); field(d, "confirmSequenceVideoEffects").checked = true
        var inverse = field(d, "invertSequenceMask"); inverse.forceActiveFocus(); tryCompare(inverse, "activeFocus", true); keyClick(Qt.Key_Space)
        verify(d.effects[0].mask.inverted && !d.impact.ready && !field(d, "confirmSequenceVideoEffects").checked)
        apply(d); compare(snapshot().sequence.formatVersion, 21)
        compare(snapshot().sequence.videoTracks[0].clips[0].effects[0].mask.keys.length, 2)
        var path = projectController.currentProjectPath, before = JSON.stringify(snapshot().sequence.videoTracks); d.close()
        verify(projectController.closeProject() && projectController.openProject(path)); compare(JSON.stringify(snapshot().sequence.videoTracks), before)
        verify(projectController.undoEditSequence(snapshot())); verify(!(snapshot().sequence.videoTracks[0].clips[0].effects || []).length)
        verify(projectController.redoEditSequence(snapshot())); compare(JSON.stringify(snapshot().sequence.videoTracks), before)
    }
    function test_maskActualFramePreview() {
        source(); var d = editor(); field(d, "sequenceEffectsKind").currentIndex = 4; field(d, "addSequenceVideoEffect").clicked()
        var m = field(d, "sequenceMaskEditor"); m.pointIndex = 1; m.movePoint(.5, 0); m.pointIndex = 2; m.movePoint(.5, 1)
        field(d, "saveSequenceMaskKey").clicked(); field(d, "sequenceMaskFrame").text = "20"
        for (var i = 0; i < 4; ++i) { m.pointIndex = i; m.movePoint(m.point[0] + .5, m.point[1]) }
        compare(d.effects[0].mask.keys.length, 2); verify(m.sample.ready, m.sample.error)
        var image = field(d, "sequenceMaskShapeImage"); tryCompare(image, "status", Image.Ready, 5000)
        var canvas = field(d, "sequenceMaskCanvas"); canvas.forceActiveFocus(); tryCompare(canvas, "activeFocus", true); waitForRendering(appWindow.contentItem)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".sequence-mask-editor.png").saved)
        apply(d); control(d.footer, "previewSavedSequenceEffects").clicked()
        var p = findChild(appWindow, "sequencePreviewDialog"); tryCompare(p, "opened", true)
        control(p.footer, "startSequencePreview").clicked(); tryCompare(sequencePreviewController, "status", "playing", 30000)
        sequencePreviewController.pause(true); tryCompare(sequencePreviewController, "status", "paused", 5000)
        var picture = field(p, "sequencePreviewImage")
        function brightness(x) { var point = picture.mapToItem(appWindow.contentItem, picture.width * x, picture.height * .5); var c = accessibilityTestProbe.windowPixel(appWindow, point.x, point.y); return c.valid ? Math.max(c.red, c.green, c.blue) : -1 }
        verify(sequencePreviewController.seekFrame(0)); tryCompare(sequencePreviewController, "positionFrame", 0, 5000)
        tryVerify(function() { return brightness(.25) > 80 && brightness(.75) >= 0 && brightness(.75) < 4 }, 5000)
        verify(sequencePreviewController.seekFrame(20)); tryCompare(sequencePreviewController, "positionFrame", 20, 5000)
        tryVerify(function() { return brightness(.75) > 80 && brightness(.25) >= 0 && brightness(.25) < 4 }, 5000)
        control(p.footer, "stopSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 15000); p.close()
    }
    function test_maskPointerAndCoordinateGuards() {
        source(); var d = editor(); field(d, "sequenceEffectsKind").currentIndex = 4; field(d, "addSequenceVideoEffect").clicked()
        field(d, "addSequenceMaskContour").clicked(); var m = field(d, "sequenceMaskEditor"), canvas = field(d, "sequenceMaskCanvas")
        waitForRendering(appWindow.contentItem)
        canvas.forceActiveFocus(); tryCompare(canvas, "activeFocus", true); waitForRendering(appWindow.contentItem)
        var pointer = field(d, "sequenceMaskPointer")
        tryVerify(function() { var top = canvas.mapToItem(appWindow.contentItem, 0, 0).y; return top >= 0 && top + canvas.height < appWindow.height }, 3000)
        mousePress(canvas, canvas.width * .25, canvas.height * .25)
        verify(pointer.pressed && pointer.dragging, "pointer state: " + pointer.pressed + "/" + pointer.dragging + "; canvas=" + canvas.width + "x" + canvas.height + "; position=" + JSON.stringify(canvas.mapToItem(appWindow.contentItem, 0, 0)))
        mouseMove(canvas, canvas.width * .3, canvas.height * .3, 30)
        mouseRelease(canvas, canvas.width * .3, canvas.height * .3)
        verify(m.point[0] > .28 && m.point[0] < .32 && m.point[1] > .28 && m.point[1] < .32, "drag result: " + JSON.stringify(m.point) + "; " + m.error)
        var before = JSON.stringify(d.effects[0].mask)
        field(d, "sequenceMaskPointX").text = "invalid"; field(d, "updateSequenceMaskPoint").clicked()
        compare(JSON.stringify(d.effects[0].mask), before); verify(m.error.length > 0)
        field(d, "sequenceMaskPointX").text = ".35"; field(d, "sequenceMaskPointY").text = ".4"; field(d, "updateSequenceMaskPoint").clicked()
        compare(m.point[0], .35); compare(m.point[1], .4); compare(m.error, "")
        field(d, "sequenceMaskFrame").text = String(d.selectedEffect.endFrame); verify(!m.sample.ready)
        verify(!field(d, "updateSequenceMaskPoint").enabled)
        field(d, "sequenceMaskFrame").text = "0"; verify(m.sample.ready); apply(d)
    }
    function test_maskOnActualInputReference() {
        source(); var before = JSON.stringify(snapshot().sequence), d = editor()
        field(d, "sequenceEffectsKind").currentIndex = 1; field(d, "addSequenceVideoEffect").clicked()
        d.setCurve("left", {value:.5, keys:[]})
        field(d, "sequenceEffectsKind").currentIndex = 4; field(d, "addSequenceVideoEffect").clicked()
        var reference = sequenceEffectReferenceController, m = field(d, "sequenceMaskEditor")
        var load = field(d, "loadSequenceEffectReference"), image = field(d, "sequenceMaskReferenceImage"), canvas = field(d, "sequenceMaskCanvas")
        verify(reference.selected && load.enabled, reference.message)
        load.forceActiveFocus(); tryCompare(load, "activeFocus", true); keyClick(Qt.Key_Space)
        verify(reference.busy && field(d, "cancelSequenceEffectReference").enabled && m.enabled)
        verify(!field(d, "applySequenceVideoEffects").enabled)
        tryCompare(reference, "busy", false, 20000); compare(reference.status, "ready", reference.message)
        tryCompare(image, "status", Image.Ready, 5000); verify(image.visible)
        var key = reference.requestKey, url = reference.imageSource
        m.pointIndex = 0; m.movePoint(.2, .2); compare(reference.requestKey, key); verify(reference.imageSource === url, "editing current geometry cleared the matching input image")
        waitForRendering(appWindow.contentItem); canvas.forceActiveFocus(); tryCompare(canvas, "activeFocus", true)
        tryVerify(function() { var top = canvas.mapToItem(appWindow.contentItem, 0, 0).y; return top >= 0 && top + canvas.height < appWindow.height }, 3000)
        function brightness(x) { var at = image.mapToItem(appWindow.contentItem, x * image.width, .6 * image.height); var c = accessibilityTestProbe.windowPixel(appWindow, at.x, at.y); return c.valid ? Math.max(c.red, c.green, c.blue) : -1 }
        tryVerify(function() { return brightness(.15) >= 0 && brightness(.15) < 6 && brightness(.8) > 60 }, 5000)
        verify(canvas.Accessible.name.indexOf("素材参照") >= 0)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".sequence-mask-reference.png").saved)
        field(d, "sequenceMaskFrame").text = "20"; compare(reference.imageSource, ""); verify(reference.requestKey !== key)
        load.clicked(); verify(reference.busy)
        field(d, "sequenceMaskFrame").text = "0"; tryCompare(reference, "busy", false, 15000)
        compare(reference.imageSource, ""); compare(reference.status, "selected")
        load.clicked(); verify(reference.busy); field(d, "cancelSequenceEffectReference").clicked()
        tryCompare(reference, "busy", false, 15000); compare(reference.status, "cancelled"); verify(!projectController.audioIoBusy)
        load.clicked(); tryCompare(reference, "busy", false, 20000); compare(reference.status, "ready", reference.message)
        var changed = JSON.parse(JSON.stringify(d.effects)); changed[0].parameters.left.value = 0; d.setEffects(changed, 1)
        compare(reference.imageSource, ""); compare(reference.status, "selected")
        compare(JSON.stringify(snapshot().sequence), before)
        load.clicked(); verify(reference.busy); d.close(); tryCompare(reference, "busy", false, 15000)
        compare(reference.imageSource, ""); compare(reference.status, "idle")
        d = editor(); field(d, "sequenceEffectsKind").currentIndex = 4; field(d, "addSequenceVideoEffect").clicked()
        field(d, "loadSequenceEffectReference").clicked(); tryCompare(reference, "busy", false, 20000); compare(reference.status, "ready", reference.message)
        verify(projectController.renameEditSequence(snapshot(), "新参照版本")); verify(d.stale); compare(reference.imageSource, "")
    }
    function test_chromaSelectionAnimationAndPersistence() {
        source(); var original = JSON.stringify(snapshot().sequence), d = editor()
        field(d, "sequenceEffectsKind").currentIndex = 5; field(d, "addSequenceVideoEffect").clicked()
        compare(d.effects[0].kind, "chromaKey")
        var reference = sequenceEffectReferenceController, chroma = field(d, "sequenceChromaKeyEditor")
        var load = field(d, "loadSequenceEffectReference"), sample = field(d, "sampleSequenceChromaColor")
        verify(!sample.enabled); load.clicked(); tryCompare(reference, "busy", false, 20000)
        compare(reference.status, "ready", reference.message); verify(sample.enabled)
        var picture = field(d, "sequenceChromaReferenceImage"), pointer = field(d, "sequenceChromaPointer")
        tryCompare(picture, "status", Image.Ready, 5000); picture.forceActiveFocus(); tryCompare(picture, "activeFocus", true)
        tryVerify(function() { var top = picture.mapToItem(appWindow.contentItem, 0, 0).y; return top >= 0 && top + picture.height < appWindow.height }, 3000)
        mousePress(pointer, pointer.width * .2, pointer.height * .3)
        mouseMove(pointer, pointer.width * .4, pointer.height * .5, 30)
        mouseRelease(pointer, pointer.width * .4, pointer.height * .5)
        verify(Math.abs(chroma.region.x - .2) < .01 && Math.abs(chroma.region.width - .2) < .01)
        sample.clicked(); verify(chroma.sampled.ready, chroma.error)
        compare(d.effects[0].parameters.keyRed.value, chroma.sampled.red)
        compare(d.effects[0].parameters.keyGreen.value, chroma.sampled.green)
        compare(d.effects[0].parameters.keyBlue.value, chroma.sampled.blue)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".sequence-chroma.png").saved)
        var selected = JSON.stringify(d.effects[0].parameters)
        field(d, "sequenceChromaRegionX").text = ".95"; verify(!sample.enabled)
        chroma.sampleRegion(); verify(chroma.error.length > 0); compare(JSON.stringify(d.effects[0].parameters), selected)
        field(d, "sequenceChromaRegionX").text = ".25"
        d.setCurve("keyRed", {value:0, keys:[{frame:0, value:.1, interpolation:"hold"}, {frame:20, value:.8, interpolation:"linear"}]})
        field(d, "sequenceChromaFrame").text = "10"; compare(reference.imageSource, ""); verify(!sample.enabled)
        load.clicked(); tryCompare(reference, "busy", false, 20000); compare(reference.status, "ready", reference.message)
        field(d, "previewSequenceVideoEffects").clicked(); verify(d.impact.ready, d.localError)
        field(d, "confirmSequenceVideoEffects").checked = true
        sample.forceActiveFocus(); tryCompare(sample, "activeFocus", true); keyClick(Qt.Key_Space)
        verify(chroma.sampled.ready, chroma.error); verify(!field(d, "confirmSequenceVideoEffects").checked)
        compare(d.effects[0].parameters.keyRed.keys.length, 3); compare(d.effects[0].parameters.keyRed.keys[0].interpolation, "hold")
        for (var name of ["keyRed", "keyGreen", "keyBlue"]) verify(d.effects[0].parameters[name].keys.some(function(k) { return k.frame === 10 }))
        compare(JSON.stringify(snapshot().sequence), original)
        apply(d); compare(snapshot().sequence.formatVersion, 22)
        var saved = JSON.stringify(snapshot().sequence), path = projectController.currentProjectPath
        d.close(); findChild(appWindow, "sequenceManagerDialog").close()
        verify(projectController.closeProject() && projectController.openProject(path)); compare(JSON.stringify(snapshot().sequence), saved)
        verify(projectController.undoEditSequence(snapshot())); verify(!(snapshot().sequence.videoTracks[0].clips[0].effects || []).length)
        verify(projectController.redoEditSequence(snapshot())); compare(snapshot().sequence.formatVersion, 22)
    }
    function test_chromaActualKeyedPlayback() {
        source(); var d = editor(); field(d, "sequenceEffectsKind").currentIndex = 5; field(d, "addSequenceVideoEffect").clicked()
        d.setCurve("similarity", {value:1, keys:[]})
        d.setCurve("strength", {value:1, keys:[{frame:0, value:0, interpolation:"linear"}, {frame:20, value:1, interpolation:"hold"}]})
        apply(d); control(d.footer, "previewSavedSequenceEffects").clicked()
        var p = findChild(appWindow, "sequencePreviewDialog"); tryCompare(p, "opened", true)
        control(p.footer, "startSequencePreview").clicked(); tryCompare(sequencePreviewController, "status", "playing", 30000)
        sequencePreviewController.pause(true); tryCompare(sequencePreviewController, "status", "paused", 5000)
        var picture = field(p, "sequencePreviewImage")
        function brightness() { var point = picture.mapToItem(appWindow.contentItem, .25 * picture.width, .5 * picture.height); var c = accessibilityTestProbe.windowPixel(appWindow, point.x, point.y); return c.valid ? Math.max(c.red, c.green, c.blue) : -1 }
        verify(sequencePreviewController.seekFrame(0)); tryCompare(sequencePreviewController, "positionFrame", 0, 5000)
        tryVerify(function() { return brightness() > 60 }, 5000)
        verify(sequencePreviewController.seekFrame(20)); tryCompare(sequencePreviewController, "positionFrame", 20, 5000)
        tryVerify(function() { return brightness() >= 0 && brightness() < 4 }, 5000)
        control(p.footer, "stopSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 15000); p.close()
        d.setField("enabled", false); apply(d); compare(snapshot().sequence.formatVersion, 22)
        compare(snapshot().sequence.videoTracks[0].clips[0].effects[0].enabled, false)
    }
    function test_filtersModesKeysPersistenceAndReview() {
        source(); var d = editor()
        var kinds = ["blur", "sharpen", "grain", "style"]
        for (var i = 0; i < kinds.length; ++i) {
            field(d, "sequenceEffectsKind").currentIndex = i + 6; field(d, "addSequenceVideoEffect").clicked()
            compare(d.selectedEffect.kind, kinds[i]); compare(field(d, "sequenceEffectMode").visible, i >= 2)
        }
        var mode = field(d, "sequenceEffectMode"); mode.currentIndex = 1; mode.activated(1); compare(d.effects[3].mode, "sepia")
        field(d, "sequenceEffectsList").currentIndex = 2; mode.currentIndex = 1; mode.activated(1); compare(d.effects[2].mode, "color")
        field(d, "sequenceEffectsList").currentIndex = 0
        var parameter = field(d, "sequenceEffectParameter"); parameter.currentIndex = parameter.model.findIndex(function(p) { return p.key === "strength" })
        key(d, 0, 0); key(d, 20, 1)
        field(d, "previewSequenceVideoEffects").clicked(); verify(d.impact.ready, d.localError)
        verify(d.impact.notices.join(" ").indexOf("创作圣经") >= 0)
        field(d, "confirmSequenceVideoEffects").checked = true; d.setCurve("radius", {value:.02, keys:[]})
        verify(!field(d, "confirmSequenceVideoEffects").checked); apply(d); compare(snapshot().sequence.formatVersion, 23)
        field(d, "sequenceEffectsList").currentIndex = 3; field(d, "moveSequenceEffectUp").clicked(); apply(d)
        compare(snapshot().sequence.videoTracks[0].clips[0].effects[2].kind, "style")
        compare(d.selectedEffect.id, snapshot().sequence.videoTracks[0].clips[0].effects[2].id)
        d.refresh(); compare(d.selectedEffect.kind, "style")
        var toggle = field(d, "sequenceEffectEnabled"); toggle.forceActiveFocus(); tryCompare(toggle, "activeFocus", true); keyClick(Qt.Key_Space)
        apply(d); verify(!snapshot().sequence.videoTracks[0].clips[0].effects[2].enabled)
        var saved = JSON.stringify(snapshot().sequence), path = projectController.currentProjectPath
        d.close(); findChild(appWindow, "sequenceManagerDialog").close()
        verify(projectController.closeProject() && projectController.openProject(path)); compare(JSON.stringify(snapshot().sequence), saved)
        verify(projectController.undoEditSequence(snapshot())); verify(snapshot().sequence.videoTracks[0].clips[0].effects[2].enabled)
        verify(projectController.redoEditSequence(snapshot())); compare(JSON.stringify(snapshot().sequence.videoTracks), JSON.stringify(JSON.parse(saved).videoTracks))
    }
    function test_filterActualStyleAnimation() {
        source(); var d = editor(); field(d, "sequenceEffectsKind").currentIndex = 9; field(d, "addSequenceVideoEffect").clicked()
        d.setCurve("strength", {value:1, keys:[{frame:0, value:0, interpolation:"linear"}, {frame:20, value:1, interpolation:"hold"}]})
        apply(d); control(d.footer, "previewSavedSequenceEffects").clicked()
        var p = findChild(appWindow, "sequencePreviewDialog"); tryCompare(p, "opened", true)
        control(p.footer, "startSequencePreview").clicked(); tryCompare(sequencePreviewController, "status", "playing", 30000)
        sequencePreviewController.pause(true); tryCompare(sequencePreviewController, "status", "paused", 5000)
        var picture = field(p, "sequencePreviewImage")
        function color() { var point = picture.mapToItem(appWindow.contentItem, .25 * picture.width, .5 * picture.height); return accessibilityTestProbe.windowPixel(appWindow, point.x, point.y) }
        verify(sequencePreviewController.seekFrame(0)); tryCompare(sequencePreviewController, "positionFrame", 0, 5000)
        tryVerify(function() { var c = color(); return c.valid && Math.max(c.red,c.green,c.blue) - Math.min(c.red,c.green,c.blue) > 20 }, 5000)
        verify(sequencePreviewController.seekFrame(20)); tryCompare(sequencePreviewController, "positionFrame", 20, 5000)
        tryVerify(function() { var c = color(); return c.valid && c.red > 10 && Math.max(c.red,c.green,c.blue) - Math.min(c.red,c.green,c.blue) < 3 }, 5000)
        control(p.footer, "stopSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 15000)
    }
    function test_emptyAndStaleScope() {
        var d = editor(); compare(d.effects.length, 0); verify(!field(d, "addSequenceVideoEffect").enabled); d.close()
        source(); d = editor(); field(d, "addSequenceVideoEffect").clicked(); field(d, "previewSequenceVideoEffects").clicked(); verify(d.impact.ready)
        verify(projectController.createEpisode("其他分集")); tryCompare(d, "visible", false)
    }
}
