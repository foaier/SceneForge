import QtQuick
import QtTest
import "../../qml" as SceneForgeApp

// Opt-in review against the ignored, licensed Mango downloads. This file is
// deliberately outside the normal test suite and carries no quality sign-off.
TestCase {
    name: "NaturalMediaProductReview"
    when: windowShown
    property var appWindow: null
    property string version: ""
    property string mediaRoot: Qt.resolvedUrl("../../build/external-media/").toString().replace(/^file:\/\/\//, "")
    Component { id: main; SceneForgeApp.Main { visible: true; width: 1100; height: 760 } }
    function snapshot() { return projectController.editSequenceSnapshot(version) }
    function localUrl(path) { return "file:///" + path }
    function field(item, name) {
        var result = findChild(item, name)
        if (result) return result
        if (item.objectName === name) return item
        for (var child of (item.children || [])) { result = field(child, name); if (result) return result }
        return null
    }
    function add(type, path, track) {
        verify(projectController.importShotMediaAsset(projectController.shots[0].id, type, localUrl(path), type === "video" ? "video_reference" : "audio_other"), projectController.errorMessage)
        var choices = sequenceSourceController.choices(snapshot(), type)
        var sourceName = path.substring(path.lastIndexOf("/") + 1)
        var matches = choices.filter(function(c) { return c.label.endsWith(sourceName) })
        compare(matches.length, 1, JSON.stringify(choices))
        var started = Date.now()
        verify(sequenceSourceController.add(snapshot(), track, matches[0].key, 0, 0))
        tryCompare(sequenceSourceController, "busy", false, 240000)
        if (sequenceSourceController.status === "confirmation_required") {
            console.info("LIMITED_SUPPORT", JSON.stringify(sequenceSourceController.supportReport))
            verify(sequenceSourceController.confirmLimited(sequenceSourceController.reviewToken, true))
            tryCompare(sequenceSourceController, "busy", false, 240000)
        }
        compare(sequenceSourceController.status, "completed", sequenceSourceController.message)
        console.info("SOURCE_READY_MS", type, Date.now() - started)
    }
    function cleanup() {
        sequencePreviewController.cancel(); tryCompare(sequencePreviewController, "busy", false, 30000); sequencePreviewController.reset()
        sequenceSourceController.cancel(); tryCompare(sequenceSourceController, "busy", false, 30000); sequenceSourceController.clearReview()
        sequenceExportController.cancel(); tryCompare(sequenceExportController, "busy", false, 30000); sequenceExportController.reset()
        if (appWindow) appWindow.destroy()
        appWindow = null
        projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 10000)
        if (projectController.hasOpenProject) verify(projectController.closeProject())
    }
    function test_authorizedMovieImportPreviewExportAndOrigins() {
        verify(sequenceProbeAvailable && sequencePlaybackAvailable)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/natural-review-" + Date.now()))
        verify(projectController.createProject("Mango 本机联合复核", "", "series"))
        verify(projectController.createScene()); verify(projectController.createShot(projectController.scenes[0].id))
        version = projectController.createEditSequence(projectController.editSequenceSnapshot(), "自然素材六秒", "中文", 24, 1, 640, 268)
        verify(version.length > 0)
        appWindow = main.createObject(null); verify(appWindow !== null)
        waitForRendering(appWindow.contentItem); appWindow.requestActivate(); tryCompare(appWindow, "active", true)
        // Explicit review interpretation, not a claim about the untagged source.
        add("video", mediaRoot + "tears_of_steel_review_cfr709.mp4", snapshot().sequence.videoTracks[0].id)
        var video = snapshot().sequence.videoTracks[0].clips[0]
        compare(video.sourceRate.numerator, 24)
        verify(projectController.changeEditSequenceClip(snapshot(), video.id, {sourceIn: 480, sourceOut: 624, start: 0}), projectController.errorMessage)
        add("audio", mediaRoot + "tears_of_steel_48k_pcm24.wav", snapshot().sequence.audioTracks[0].id)
        var audio = snapshot().sequence.audioTracks[0].clips[0]
        verify(projectController.changeEditSequenceClip(snapshot(), audio.id, {sourceIn: 960000, sourceOut: 1248000, start: 0}), projectController.errorMessage)
        var before = JSON.stringify(snapshot())
        var manager = findChild(appWindow, "sequenceManagerDialog")
        manager.showManager(version); tryCompare(manager, "opened", true)
        var p = findChild(appWindow, "sequencePreviewDialog")
        p.showPreview(snapshot()); tryCompare(p, "opened", true)
        verify(p.previewPlan.ready, p.previewPlan.error)
        var started = Date.now()
        field(p.footer, "startSequencePreview").clicked()
        tryCompare(sequencePreviewController, "busy", false, 240000)
        compare(sequencePreviewController.status, "completed", sequencePreviewController.message)
        console.info("PREVIEW_MS", Date.now() - started, "REPORT", JSON.stringify(sequencePreviewController.report))
        compare(sequencePreviewController.report.playedSamples, 288000)
        waitForRendering(appWindow.contentItem)
        verify(accessibilityTestProbe.captureWindow(appWindow, mediaRoot + "natural-product-review-preview.png").saved)
        p.close(); compare(JSON.stringify(snapshot()), before)
        var options = {maximumDimension: 720, rateNumerator: 24, rateDenominator: 1, audioChannels: 2, videoBitrate: 4000000}
        verify(sequenceExportController.prepare(snapshot(), options))
        tryCompare(sequenceExportController, "busy", false, 240000)
        if (sequenceExportController.status === "confirmation_required") {
            verify(sequenceExportController.confirmLimited(sequenceExportController.report.compatibility.digest, true))
            tryCompare(sequenceExportController, "busy", false, 240000)
        }
        compare(sequenceExportController.status, "preview", sequenceExportController.message)
        sequenceExportController.setAcknowledged(true)
        var stem = mediaRoot + "natural-product-review-" + Date.now()
        started = Date.now(); verify(sequenceExportController.exportTo(localUrl(stem)))
        tryCompare(sequenceExportController, "busy", false, 240000)
        compare(sequenceExportController.status, "completed", sequenceExportController.message)
        console.info("EXPORT_MS", Date.now() - started, "REPORT", JSON.stringify(sequenceExportController.report))
        var manifest = accessibilityTestProbe.readLocalJsonObject(stem + ".sceneforge.json")
        verify(manifest.ok); compare(manifest.object.encodedMedia.videoFrameCount, 144)
        compare(manifest.object.encodedMedia.audioSampleCount, 288000)
        verify(video.source.sha256.length === 64 && audio.source.sha256.length === 64)
        verify(manifest.object.sources.some(function(s) { return JSON.stringify(s).indexOf(video.source.sha256) >= 0 }))
        verify(manifest.object.sources.some(function(s) { return JSON.stringify(s).indexOf(audio.source.sha256) >= 0 }))
        compare(JSON.stringify(snapshot()), before)
        console.info("OUTPUT", stem, "SNAPSHOT", JSON.stringify(snapshot()))
    }
}
