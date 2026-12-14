import QtQuick
import QtQuick.Window
import QtTest
import "../../qml" as SceneForgeApp

// Opt-in product-path review against the ignored, licensed Mango EXR plates.
// Passing this workflow proves playback integration only; it does not sign off
// matte quality or authorize redistribution of the actor's image.
TestCase {
    name: "NaturalGreenscreenProductReview"
    when: windowShown
    property var appWindow: null
    property string version: ""
    property string mediaRoot: Qt.resolvedUrl("../../build/external-media/mango-shot-04_1a/").toString().replace(/^file:\/\/\//, "")
    Component { id: main; SceneForgeApp.Main { visible: true; width: 1100; height: 760 } }

    function field(item, name) {
        var result = findChild(item, name)
        if (result) return result
        if (item.objectName === name) return item
        for (var child of (item.children || [])) { result = field(child, name); if (result) return result }
        return null
    }
    function snapshot() { return projectController.editSequenceSnapshot(version) }
    function addNaturalClip(clipFile, expectedPixelFormat, expectedFrameCount) {
        var path = mediaRoot + clipFile
        verify(projectController.importShotMediaAsset(projectController.shots[0].id, "video", "file:///" + path, "video_reference"), projectController.errorMessage)
        var choices = sequenceSourceController.choices(snapshot(), "video")
        var matches = choices.filter(function(c) { return c.label.endsWith(clipFile) })
        compare(matches.length, 1, JSON.stringify(choices))
        verify(sequenceSourceController.add(snapshot(), snapshot().sequence.videoTracks[0].id, matches[0].key, 0, 0))
        tryCompare(sequenceSourceController, "busy", false, 60000)
        if (sequenceSourceController.status === "confirmation_required") {
            console.info("LIMITED_SUPPORT", JSON.stringify(sequenceSourceController.supportReport))
            verify(sequenceSourceController.confirmLimited(sequenceSourceController.reviewToken, true))
            tryCompare(sequenceSourceController, "busy", false, 60000)
        }
        compare(sequenceSourceController.status, "completed", sequenceSourceController.message)
        compare(snapshot().sequence.videoTracks[0].clips[0].sourceFrameCount, expectedFrameCount || 3)
        var pixelFormat = sequenceSourceController.supportReport.facts.filter(function(f) { return f.key === "pixelFormat" })
        var bitDepth = sequenceSourceController.supportReport.facts.filter(function(f) { return f.key === "bitDepth" })
        compare(pixelFormat.length, 1, JSON.stringify(sequenceSourceController.supportReport))
        compare(pixelFormat[0].value, expectedPixelFormat)
        compare(bitDepth.length, 1, JSON.stringify(sequenceSourceController.supportReport))
        compare(bitDepth[0].value, expectedPixelFormat === "yuv420p10le" ? "10 位" : "8 位")
    }
    function cleanup() {
        sequenceEffectReferenceController.clear(); tryCompare(sequenceEffectReferenceController, "busy", false, 15000)
        sequencePreviewController.cancel(); tryCompare(sequencePreviewController, "busy", false, 15000); sequencePreviewController.reset()
        sequenceSourceController.cancel(); tryCompare(sequenceSourceController, "busy", false, 15000); sequenceSourceController.clearReview()
        if (appWindow) appWindow.destroy()
        appWindow = null
        projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 10000)
        if (projectController.hasOpenProject) verify(projectController.closeProject())
    }
    function test_importKeyAndPlayNaturalFrames_data() {
        return [
            {tag: "8-bit-yuv420", clipFile: "natural-greenscreen-3frames-709.mkv", pixelFormat: "yuv420p", sourceFrames: 3, previewFrames: 3},
            {tag: "10-bit-yuv420", clipFile: "natural-greenscreen-3frames-709-10bit.mkv", pixelFormat: "yuv420p10le", sourceFrames: 3, previewFrames: 3},
            {tag: "10-bit-contiguous-motion", clipFile: "natural-greenscreen-60-70-10bit.mkv", pixelFormat: "yuv420p10le", sourceFrames: 11, previewFrames: 11}
        ]
    }
    function test_importKeyAndPlayNaturalFrames(data) {
        verify(sequenceProbeAvailable && sequencePlaybackAvailable)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/natural-key-" + Date.now()))
        verify(projectController.createProject("Mango 自然绿幕效果复核", "", "series"))
        verify(projectController.createScene()); verify(projectController.createShot(projectController.scenes[0].id))
        version = projectController.createEditSequence(projectController.editSequenceSnapshot(), "自然绿幕帧序列", "中文", 25, 1, 640, 338)
        verify(version.length > 0)
        appWindow = main.createObject(null); verify(appWindow !== null)
        waitForRendering(appWindow.contentItem); appWindow.requestActivate(); tryCompare(appWindow, "active", true)
        addNaturalClip(data.clipFile, data.pixelFormat, data.sourceFrames)

        var before = JSON.stringify(snapshot())
        var manager = findChild(appWindow, "sequenceManagerDialog"); manager.showManager(version); tryCompare(manager, "opened", true)
        field(manager.contentItem, "openSequenceVideoEffects").clicked()
        var dialog = findChild(appWindow, "sequenceVideoEffectsDialog"); tryCompare(dialog, "opened", true)
        field(dialog, "sequenceEffectsKind").currentIndex = 5
        field(dialog, "addSequenceVideoEffect").clicked(); compare(dialog.effects[0].kind, "chromaKey")

        var reference = sequenceEffectReferenceController
        field(dialog, "loadSequenceEffectReference").clicked(); tryCompare(reference, "busy", false, 30000)
        compare(reference.status, "ready", reference.message)
        var chroma = field(dialog, "sequenceChromaKeyEditor")
        field(dialog, "sequenceChromaRegionX").text = ".10"
        field(dialog, "sequenceChromaRegionY").text = ".10"
        field(dialog, "sequenceChromaRegionWidth").text = ".10"
        field(dialog, "sequenceChromaRegionHeight").text = ".10"
        field(dialog, "sampleSequenceChromaColor").clicked(); verify(chroma.sampled.ready, chroma.error)
        verify(chroma.sampled.green > chroma.sampled.red * 1.5 && chroma.sampled.green > chroma.sampled.blue * 1.5,
            "selected region was not the green screen")

        // Explicit review values chosen from three stills plus 11 contiguous
        // frames. This is a parameter experiment, not a matte-quality sign-off.
        dialog.setCurve("similarity", {value: .23, keys: []})
        dialog.setCurve("softness", {value: .08, keys: []})
        dialog.setCurve("feather", {value: .003, keys: []})
        dialog.setCurve("spill", {value: 1, keys: []})
        field(dialog, "previewSequenceVideoEffects").clicked(); verify(dialog.impact.ready, dialog.localError)
        field(dialog, "confirmSequenceVideoEffects").checked = true
        field(dialog, "applySequenceVideoEffects").clicked(); verify(!dialog.stale, dialog.localError)
        compare(snapshot().sequence.videoTracks[0].clips[0].effects[0].parameters.similarity.value, .23)
        compare(snapshot().sequence.videoTracks[0].clips[0].effects[0].parameters.feather.value, .003)
        var saved = JSON.stringify(snapshot()); verify(saved !== before)

        field(dialog.footer, "previewSavedSequenceEffects").clicked()
        var preview = findChild(appWindow, "sequencePreviewDialog"); tryCompare(preview, "opened", true)
        field(preview.footer, "startSequencePreview").clicked()
        tryCompare(sequencePreviewController, "busy", false, 60000)
        compare(sequencePreviewController.status, "completed", sequencePreviewController.message)
        compare(sequencePreviewController.report.publishedVideoFrames, data.previewFrames)
        var image = field(preview, "sequencePreviewImage")
        var previewWindow = image.Window.window
        verify(previewWindow !== null)
        var scroll = field(preview, "sequencePreviewScroll")
        // ScrollView keeps the image at a negative offset in its full content
        // until it is brought into the visible window; sample only after that.
        var imagePosition = image.mapToItem(scroll.contentItem, 0, 0)
        scroll.contentItem.contentY = Math.max(0, -imagePosition.y)
        waitForRendering(previewWindow.contentItem)
        var previewName = data.clipFile.replace(".mkv", "-product-preview-feather3-scrollcontentfix.png")
        verify(accessibilityTestProbe.captureWindow(previewWindow, mediaRoot + previewName).saved)
        function pixelAt(x, y) {
            var point = image.mapToItem(previewWindow.contentItem, x * image.width, y * image.height)
            return accessibilityTestProbe.windowPixel(previewWindow, point.x, point.y)
        }
        // The preview control letterboxes the 480:253 video within a wide box;
        // these image-item coordinates map to source backdrop (1500, 400) and
        // the hanging actor instead of the left light panel.
        var screen = pixelAt(.67, .4), actor = pixelAt(.48, .4)
        console.info("NATURAL_GREEN_PIXELS", data.pixelFormat, JSON.stringify(screen), JSON.stringify(actor))
        verify(screen.valid && Math.max(screen.red, screen.green, screen.blue) < 10,
            "keyed green background did not become transparent over the black preview canvas")
        verify(actor.valid && Math.max(actor.red, actor.green, actor.blue) > 25,
            "the foreground subject disappeared during natural footage playback")
        console.info("NATURAL_GREEN_PREVIEW", JSON.stringify(sequencePreviewController.report))
        preview.close(); dialog.close()
        compare(JSON.stringify(snapshot()), saved)
    }
}
