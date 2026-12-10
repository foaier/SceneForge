import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "MediaSupportWorkflow"
    when: windowShown
    property var appWindow: null
    property string version: ""
    Component { id: main; SceneForgeApp.Main { visible: true; width: 1024; height: 768 } }
    function control(item, name) {
        var found = findChild(item, name)
        if (found) return found
        if (item.objectName === name) return item
        for (var child of (item.children || [])) { found = control(child, name); if (found) return found }
        return null
    }
    function snapshot() { return projectController.editSequenceSnapshot(version) }
    function localUrl(path) { return "file:///" + path.replace(/\\/g, "/") }
    function init() {
        failOnWarning(/file:.*(MediaSupport|SequenceLimitedSource).*qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/media-support-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("媒体范围", "", "series")); verify(projectController.createScene())
        verify(projectController.createShot(projectController.scenes[0].id))
        version = projectController.createEditSequence(projectController.editSequenceSnapshot(), "原版", "中文", 25, 1, 320, 180)
        verify(version.length > 0)
        appWindow = main.createObject(null); verify(appWindow !== null); appWindow.requestActivate(); tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        mediaCapabilityController.cancel(); tryCompare(mediaCapabilityController, "busy", false, 15000); mediaCapabilityController.reset()
        mediaExtractionController.cancel(); tryCompare(mediaExtractionController, "busy", false, 30000); mediaExtractionController.reset()
        sequenceSourceController.cancel(); tryCompare(sequenceSourceController, "busy", false, 15000); sequenceSourceController.clearReview()
        sequencePreviewController.cancel(); tryCompare(sequencePreviewController, "busy", false, 15000); sequencePreviewController.reset()
        if (appWindow) appWindow.destroy()
        appWindow = null; projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }
    function manager() {
        control(appWindow.contentItem, "openSequenceManager").clicked()
        var result = findChild(appWindow, "sequenceManagerDialog"); tryCompare(result, "opened", true); return result
    }
    function openSupport() {
        var m = manager(); control(m.contentItem, "openMediaSupport").clicked()
        var dialog = findChild(appWindow, "mediaSupportDialog"); tryCompare(dialog, "opened", true); return dialog
    }
    function inspect(dialog) {
        control(dialog.contentItem, "inspectMediaStreams").clicked()
        tryCompare(mediaCapabilityController, "busy", false, 15000)
        compare(mediaCapabilityController.status, "completed", mediaCapabilityController.message)
        var stream = control(dialog.contentItem, "mediaSupportStream")
        stream.currentIndex = 0; stream.activated(0)
        control(dialog.contentItem, "inspectMediaActual").clicked()
        tryCompare(mediaCapabilityController, "busy", false, 15000)
        compare(mediaCapabilityController.status, "completed", mediaCapabilityController.message)
    }
    function test_actualAndUnknownFactsAndNoWrites() {
        verify(projectController.importShotMediaAsset(projectController.shots[0].id, "video", localVideoTimingFixture, "video_reference"))
        var baseline = JSON.stringify(snapshot()), dialog = openSupport()
        inspect(dialog); compare(mediaCapabilityController.report.status, "pending")
        verify(!mediaCapabilityController.report.canProcess)
        verify(mediaCapabilityController.report.facts.some(function(f) { return f.key === "colorTransfer" && f.value === "未知" && !f.known }))
        compare(JSON.stringify(snapshot()), baseline)
        dialog.close()
        verify(projectController.importShotMediaAsset(projectController.shots[0].id, "audio", localWaveFixture, "audio_other"))
        var m = findChild(appWindow, "sequenceManagerDialog"); m.refresh(version)
        control(m.contentItem, "openMediaSupport").clicked(); tryCompare(dialog, "opened", true)
        var asset = control(dialog.contentItem, "mediaSupportAsset")
        var index = dialog.availableAssets.findIndex(function(a) { return a.registeredType === "audio" })
        verify(index >= 0); asset.currentIndex = index; asset.activated(index)
        inspect(dialog); compare(mediaCapabilityController.report.status, "supported")
        var exportOp = mediaCapabilityController.report.operations.filter(function(o) { return o.key === "export" })[0]
        compare(exportOp.status, "limited"); verify(exportOp.allowed && exportOp.requiresConfirmation)
        verify(exportOp.description.indexOf("PCM WAV") >= 0, exportOp.description)
        verify(projectController.renameEditSequence(snapshot(), "新版")); compare(mediaCapabilityController.status, "stale")
        verify(!control(dialog.contentItem, "inspectMediaActual").enabled)
        dialog.close(); m.close(); compare(mediaCapabilityController.status, "idle")
    }
    function test_extractsInspectedVideoFrameAndAudioWithProvenance() {
        if (!sequenceProbeAvailable) skip("本机未配置实际媒体探测工作进程")
        var shotId = projectController.shots[0].id
        verify(projectController.importShotMediaAsset(shotId, "video", localRec709VideoFixture, "video_reference"), projectController.errorMessage)
        verify(projectController.importShotMediaAsset(shotId, "audio", localAudioExportFixture, "audio_other"), projectController.errorMessage)
        var before = JSON.stringify(projectController.mediaAssets)
        var dialog = openSupport()
        var assetChoice = control(dialog.contentItem, "mediaSupportAsset")
        var videoIndex = dialog.availableAssets.findIndex(function(asset) { return asset.registeredType === "video" })
        verify(videoIndex >= 0); assetChoice.currentIndex = videoIndex; assetChoice.activated(videoIndex)
        inspect(dialog)
        var videoAssetId = dialog.selectedAsset
        var videoStreamIndex = dialog.selectedStream
        var videoAsset = projectController.mediaAssets.find(function(asset) { return asset.id === videoAssetId })
        verify(videoAsset)
        var extractFrame = control(dialog.contentItem, "extractMediaFrame")
        verify(extractFrame.visible && extractFrame.enabled)
        control(dialog.contentItem, "mediaExtractFrame").value = 5
        var framePath = documentExportDirectory + "/support-extracted-frame-" + Date.now() + ".png"
        verify(mediaExtractionController.extractFrame(dialog.baseline, videoAssetId, videoStreamIndex, 5, localUrl(framePath)))
        tryCompare(mediaExtractionController, "busy", false, 30000)
        compare(mediaExtractionController.status, "completed", mediaExtractionController.message)
        compare(mediaExtractionController.kind, "frame-png")
        verify(accessibilityTestProbe.localFileSize(framePath) > 0)
        var frameManifest = accessibilityTestProbe.readLocalJsonObject(framePath.replace(/\.png$/, ".sceneforge.json"))
        verify(frameManifest.ok)
        compare(frameManifest.object.outputKind, "frame-png")
        compare(frameManifest.object.sourceAssetId, videoAssetId)
        compare(frameManifest.object.sourceSha256, videoAsset.sha256)
        compare(frameManifest.object.sourceStreamIndex, videoStreamIndex)
        compare(frameManifest.object.sourceMediaType, "video")
        compare(JSON.stringify(projectController.mediaAssets), before)

        tryCompare(mediaCapabilityController, "busy", false, 15000)
        compare(mediaCapabilityController.status, "completed", mediaCapabilityController.message)
        assetChoice = control(dialog.contentItem, "mediaSupportAsset")
        var audioIndex = dialog.availableAssets.findIndex(function(asset) { return asset.registeredType === "audio" })
        verify(audioIndex >= 0); assetChoice.currentIndex = audioIndex; assetChoice.activated(audioIndex)
        inspect(dialog)
        var audioAssetId = dialog.selectedAsset
        var audioStreamIndex = dialog.selectedStream
        var audioAsset = projectController.mediaAssets.find(function(asset) { return asset.id === audioAssetId })
        verify(audioAsset)
        var extractAudio = control(dialog.contentItem, "extractMediaAudio")
        verify(extractAudio.visible && extractAudio.enabled)
        var audioPath = documentExportDirectory + "/support-extracted-audio-" + Date.now() + ".wav"
        verify(mediaExtractionController.extractAudio(dialog.baseline, audioAssetId, audioStreamIndex, localUrl(audioPath)))
        tryCompare(mediaExtractionController, "busy", false, 30000)
        compare(mediaExtractionController.status, "completed", mediaExtractionController.message)
        compare(mediaExtractionController.kind, "audio-float-wav")
        verify(accessibilityTestProbe.localFileSize(audioPath) > 44)
        var audioManifest = accessibilityTestProbe.readLocalJsonObject(audioPath.replace(/\.wav$/, ".sceneforge.json"))
        verify(audioManifest.ok)
        compare(audioManifest.object.outputKind, "audio-float-wav")
        compare(audioManifest.object.sourceAssetId, audioAssetId)
        compare(audioManifest.object.sourceSha256, audioAsset.sha256)
        compare(audioManifest.object.sourceStreamIndex, audioStreamIndex)
        compare(audioManifest.object.sourceMediaType, "audio")
        compare(JSON.stringify(projectController.mediaAssets), before)
    }
    function test_emptyMatrixKeyboardAndCancel() {
        var dialog = openSupport(); compare(dialog.availableAssets.length, 0)
        var pages = control(dialog.contentItem, "mediaSupportPages"); pages.currentIndex = 1
        verify(mediaCapabilityController.matrix.length >= 10)
        var exportScope = mediaCapabilityController.matrix.filter(function(r) { return r.scope === "剪辑版本成片导出" })[0]
        verify(exportScope && exportScope.description.indexOf("PCM WAV") >= 0 && exportScope.description.indexOf("2 GiB") >= 0)
        verify(mediaCapabilityController.matrix.some(function(r) { return r.scope.indexOf("轨") >= 0 || r.description.indexOf("128") >= 0 }))
        pages.forceActiveFocus(); tryCompare(pages, "activeFocus", true); keyClick(Qt.Key_Left)
        var close = control(dialog.footer, "closeMediaSupport"); close.forceActiveFocus(); tryCompare(close, "activeFocus", true)
        verify(accessibilityTestProbe.accessibleState(close).name.length > 0)
        dialog.close(); verify(projectController.importShotMediaAsset(projectController.shots[0].id, "audio", localWaveFixture, "audio_other"))
        var m = findChild(appWindow, "sequenceManagerDialog"); m.refresh(version); control(m.contentItem, "openMediaSupport").clicked()
        tryCompare(dialog, "opened", true); control(dialog.contentItem, "inspectMediaStreams").clicked()
        control(dialog.footer, "cancelMediaInspection").clicked(); tryCompare(mediaCapabilityController, "busy", false, 15000)
        compare(mediaCapabilityController.status, "cancelled"); compare(mediaCapabilityController.streams.length, 0)
        control(dialog.contentItem, "inspectMediaStreams").clicked(); tryCompare(mediaCapabilityController, "busy", false, 15000)
        compare(mediaCapabilityController.status, "completed")
        appWindow.height = 620
        for (var name of ["mediaSupportAsset", "inspectMediaStreams", "mediaSupportStream"]) {
            var item = control(dialog.contentItem, name); item.forceActiveFocus(); tryCompare(item, "activeFocus", true)
            verify(accessibilityTestProbe.accessibleState(item).name.length > 0)
        }
        waitForRendering(appWindow.contentItem)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".media-support.png").saved)
        m.close(); tryCompare(dialog, "visible", false); compare(mediaCapabilityController.status, "idle")
    }
    function addLimited(m) {
        control(m.contentItem, "addSequenceSource_" + m.sequence.audioTracks[0].id).clicked()
        var source = findChild(appWindow, "sequenceSourceDialog"); tryCompare(source, "opened", true)
        control(source.footer, "confirmSequenceSource").clicked(); tryCompare(sequenceSourceController, "busy", false, 15000)
        compare(sequenceSourceController.status, "confirmation_required", sequenceSourceController.message)
        var dialog = findChild(appWindow, "sequenceLimitedSourceDialog"); tryCompare(dialog, "opened", true); return dialog
    }
    function test_limitedSourceAndPreviewExplicitConsent() {
        verify(projectController.importShotMediaAsset(projectController.shots[0].id, "audio", localStereoWaveFixture, "audio_other"))
        verify(projectController.changeEditSequenceFormat(snapshot(), {width:320,height:180,channels:1,rateNumerator:25,rateDenominator:1}, true))
        var m = manager(), baseline = JSON.stringify(snapshot()), dialog = addLimited(m)
        verify(!control(dialog.footer, "confirmLimitedSource").enabled)
        compare(JSON.stringify(snapshot()), baseline)
        control(dialog.footer, "cancelLimitedSource").clicked(); tryCompare(dialog, "visible", false)
        compare(sequenceSourceController.status, "idle"); compare(JSON.stringify(snapshot()), baseline)
        dialog = addLimited(m)
        control(dialog.contentItem, "acceptLimitedSource").checked = true
        control(dialog.footer, "confirmLimitedSource").clicked(); tryCompare(sequenceSourceController, "busy", false, 15000)
        compare(sequenceSourceController.status, "completed", sequenceSourceController.message)
        tryCompare(dialog, "visible", false); compare(m.sequence.audioTracks[0].clips.length, 1)
        control(m.contentItem, "openSequencePreview").clicked()
        var preview = findChild(appWindow, "sequencePreviewDialog"); tryCompare(preview, "opened", true)
        control(preview.footer, "startSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 30000)
        compare(sequencePreviewController.status, "confirmation_required", sequencePreviewController.message)
        verify(!sequencePreviewController.frameAvailable); verify(!control(preview.contentItem, "confirmLimitedSequencePreview").enabled)
        control(preview.contentItem, "acceptLimitedSequencePreview").checked = true
        control(preview.contentItem, "confirmLimitedSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 30000)
        compare(sequencePreviewController.status, "completed", sequencePreviewController.message)
        verify(sequencePreviewController.report.playbackCompleted)
    }
}
