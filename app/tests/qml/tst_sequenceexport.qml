import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "SequenceExportWorkflow"
    when: windowShown
    property var appWindow: null
    property string version: ""
    Component { id: main; SceneForgeApp.Main { visible: true; width: 1024; height: 760 } }

    function control(item, name) {
        var found = findChild(item, name)
        if (found) return found
        if (item && item.objectName === name) return item
        for (var child of (item ? item.children || [] : [])) { found = control(child, name); if (found) return found }
        return null
    }
    function snapshot() { return projectController.editSequenceSnapshot(version) }
    function localUrl(path) { return "file:///" + path.replace(/\\/g, "/") }

    function init() {
        failOnWarning(/file:.*(SequenceExport|SequenceManagerDialog).*qml/)
        verify(sequenceProbeAvailable && sequencePlaybackAvailable)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/sequence-export-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("成片输出", "", "series"))
        verify(projectController.createScene()); verify(projectController.createShot(projectController.scenes[0].id))
        version = projectController.createEditSequence(projectController.editSequenceSnapshot(), "测试剪辑", "中文", 25, 1, 320, 180)
        verify(version.length > 0)
        appWindow = main.createObject(null); verify(appWindow !== null)
        appWindow.requestActivate(); tryCompare(appWindow, "active", true)
    }

    function cleanup() {
        sequenceExportController.cancel(); tryCompare(sequenceExportController, "busy", false, 30000); sequenceExportController.reset()
        mediaExtractionController.cancel(); tryCompare(mediaExtractionController, "busy", false, 30000); mediaExtractionController.reset()
        mediaCapabilityController.cancel(); tryCompare(mediaCapabilityController, "busy", false, 15000); mediaCapabilityController.reset()
        sequenceSourceController.cancel(); tryCompare(sequenceSourceController, "busy", false, 15000); sequenceSourceController.clearReview()
        sequencePreviewController.cancel(); tryCompare(sequencePreviewController, "busy", false, 45000); sequencePreviewController.reset()
        videoProxyController.cancel(); tryCompare(videoProxyController, "busy", false, 30000); videoProxyController.reset()
        if (appWindow) appWindow.destroy()
        appWindow = null
        projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }

    function addKnownVideo() {
        verify(projectController.importShotMediaAsset(projectController.shots[0].id, "video", localRec709VideoFixture, "video_reference"))
        var before = snapshot(), choices = sequenceSourceController.choices(before, "video")
        verify(choices.length > 0)
        verify(sequenceSourceController.add(before, before.sequence.videoTracks[0].id, choices[0].key, 0, 0))
        tryCompare(sequenceSourceController, "busy", false, 30000)
        compare(sequenceSourceController.status, "completed", sequenceSourceController.message)
    }

    function addKnownAudio() {
        verify(projectController.importShotMediaAsset(projectController.shots[0].id, "audio", localAudioExportFixture, "audio_other"))
        var before = snapshot(), track = before.sequence.audioTracks[0].id
        var choices = sequenceSourceController.choices(before, "audio")
        verify(choices.length > 0)
        verify(sequenceSourceController.add(before, track, choices[0].key, 0, 0))
        tryCompare(sequenceSourceController, "busy", false, 30000)
        compare(sequenceSourceController.status, "completed", sequenceSourceController.message)
        compare(projectController.editSequenceSnapshot(version).sequence.audioTracks[0].clips.length, 1)
    }

    function addHdrVideo() {
        verify(projectController.importShotMediaAsset(projectController.shots[0].id, "video", localHdrVideoFixture, "video_reference"))
        var before = snapshot(), track = before.sequence.videoTracks[0].id
        var choice = sequenceSourceController.choices(before, "video")[0]
        verify(choice)
        verify(sequenceSourceController.add(before, track, choice.key, 0, 0))
        tryCompare(sequenceSourceController, "busy", false, 30000)
        compare(sequenceSourceController.status, "confirmation_required", sequenceSourceController.message)
        verify(sequenceSourceController.supportReport.requiresConfirmation)
        verify(sequenceSourceController.confirmLimited(sequenceSourceController.reviewToken, true))
        tryCompare(sequenceSourceController, "busy", false, 30000)
        compare(sequenceSourceController.status, "completed", sequenceSourceController.message)
    }

    function openExport() {
        var manager = findChild(appWindow, "sequenceManagerDialog")
        manager.showManager(version); tryCompare(manager, "opened", true)
        control(manager.contentItem, "openSequenceExport").clicked()
        var dialog = findChild(appWindow, "sequenceExportDialog"); tryCompare(dialog, "opened", true)
        return dialog
    }

    function prepareAndAcknowledge(dialog) {
        verify(dialog.planReady, JSON.stringify(dialog.planView))
        control(dialog.contentItem, "prepareSequenceExport").clicked()
        tryCompare(sequenceExportController, "busy", false, 90000)
        verify(sequenceExportController.status === "preview" || sequenceExportController.status === "confirmation_required",
            sequenceExportController.message)
        if (sequenceExportController.status === "confirmation_required") {
            var limited = control(dialog.contentItem, "sequenceExportLimitedReview")
            verify(limited.visible); limited.forceActiveFocus(); tryCompare(limited, "activeFocus", true); keyClick(Qt.Key_Space)
            verify(limited.checked)
            control(dialog.contentItem, "confirmSequenceExportLimited").clicked()
        }
        compare(sequenceExportController.status, "preview", sequenceExportController.message)
        var acknowledgement = control(dialog.contentItem, "sequenceExportAcknowledgement")
        verify(acknowledgement.visible); acknowledgement.forceActiveFocus(); tryCompare(acknowledgement, "activeFocus", true)
        keyClick(Qt.Key_Space); verify(acknowledgement.checked)
        verify(sequenceExportController.canExport, sequenceExportController.message)
    }

    function test_completeExportIndependentDecodeProvenanceAndNoOverwrite() {
        addKnownVideo()
        var before = JSON.stringify(snapshot()), dialog = openExport()
        verify(dialog.planReady)
        compare(dialog.planView.frameCount, 30); compare(dialog.planView.audioSampleCount, 48000)
        compare(dialog.planView.width, 320); compare(dialog.planView.height, 180)
        prepareAndAcknowledge(dialog)
        compare(JSON.stringify(snapshot()), before)

        var stem = documentExportDirectory + "/sequence-export-complete-" + Date.now()
        verify(sequenceExportController.exportTo(localUrl(stem)))
        tryCompare(sequenceExportController, "busy", false, 120000)
        compare(sequenceExportController.status, "completed", sequenceExportController.message)
        var result = sequenceExportController.report
        var outputDigest = result.outputSha256
        compare(result.encodedMedia.videoFrameCount, 30)
        compare(result.encodedMedia.width, 320); compare(result.encodedMedia.height, 180)
        compare(result.encodedMedia.frameRateNumerator, 30); compare(result.encodedMedia.frameRateDenominator, 1)
        compare(result.encodedMedia.audioSampleCount, 48000); compare(result.encodedMedia.audioSampleRate, 48000)
        compare(result.encodedMedia.audioChannels, 2); compare(result.encodedMedia.colorSpace, "bt709")
        compare(result.encodedMedia.fileLabel || "", "")
        compare(result.visibleLabelStatus, "optional_omitted")
        compare(result.encodedMedia.colorPrimaries, "bt709"); compare(result.encodedMedia.colorTransfer, "bt709")
        var outputPath = stem + ".mp4"
        verify(accessibilityTestProbe.localFileSize(outputPath) > 0)
        var manifest = accessibilityTestProbe.readLocalJsonObject(stem + ".sceneforge.json")
        verify(manifest.ok)
        compare(manifest.object.outputSha256, outputDigest)
        compare(manifest.object.encodedMedia.audioSampleCount, 48000)
        verify(manifest.object.sources.length > 0)
        compare(JSON.stringify(snapshot()), before)
        var exportedBytes = result.outputBytes
        verify(exportedBytes > 0)

        dialog.showExport(snapshot())
        prepareAndAcknowledge(dialog)
        verify(!sequenceExportController.exportTo(localUrl(outputPath)))
        verify(sequenceExportController.message.indexOf("不会覆盖") >= 0)
        compare(accessibilityTestProbe.localFileSize(outputPath), exportedBytes)
    }

    function test_requiredFileLabelsWrittenAndReadBack() {
        addKnownVideo()
        var asset = projectController.trustAssets.find(item => item.kind === "media")
        var source = projectController.trustAssetSnapshot(asset.key)
        verify(projectController.saveTrustRights(source, Object.assign({}, source.asset.userDeclaration, {origin: "ai_generated"})), projectController.errorMessage)
        var before = JSON.stringify(snapshot()), dialog = openExport()
        control(dialog.contentItem, "exportRequiredFileLabel").checked = true
        control(dialog.contentItem, "exportRequiredVisibleLabel").checked = true
        control(dialog.contentItem, "exportLabelRequirementSource").text = "测试交付约定 v1"
        control(dialog.contentItem, "exportIncludeGraphics").checked = false
        control(dialog.contentItem, "exportIncludeSubtitles").checked = false
        dialog.updatePlan()
        verify(dialog.deliveryWorkspace.labels.requiredFileLabel)
        verify(!control(dialog.contentItem, "exportIncludeFileLabel").enabled)
        prepareAndAcknowledge(dialog)
        var mandatory = sequenceExportController.report.deliveryReview.findings.find(row => row.code === "file_label_unknown")
        verify(mandatory && !mandatory.canIgnore)
        verify(!sequenceExportController.reviewDeliveryFinding(mandatory.id, "ignored", "不得绕过"))
        var stem = documentExportDirectory + "/required-label-" + Date.now()
        verify(sequenceExportController.exportTo(localUrl(stem)))
        tryCompare(sequenceExportController, "busy", false, 120000)
        compare(sequenceExportController.status, "completed", sequenceExportController.message)
        var result = sequenceExportController.report
        compare(result.encodedMedia.fileLabelStatus, "read_back_matched")
        compare(JSON.parse(result.encodedMedia.fileLabel).format, "sceneforge.provenance.v1")
        compare(JSON.parse(result.encodedMedia.fileLabel).classification, "contains_ai_generated_or_assisted")
        compare(result.visibleLabelStatus, "rendered_all_frames")
        compare(result.contentCredentialStatus, "not_preserved_by_reencoding")
        var framePath = documentImportScreenshotPath + ".required-label-frame.png"
        verify(accessibilityTestProbe.decodeVideoFramePng(stem + ".mp4", framePath).ok)
        compare(JSON.stringify(snapshot()), before)
        control(dialog.contentItem, "exportRequiredFileLabel").checked = false
        control(dialog.contentItem, "exportRequiredVisibleLabel").checked = false
    }

    function test_deliveryScopeSubtitleExchangeAndReviewReasons() {
        addKnownVideo(); addKnownAudio()
        verify(projectController.createSubtitleTrack("中文"))
        var track = projectController.subtitleTracks[0].id
        verify(projectController.createSubtitleSegment(projectController.subtitleTrackSnapshot(track),
            {text: "交付字幕", speakerLabel: "旁白", kind: "dialogue", startMilliseconds: 100, endMilliseconds: 900}))
        verify(projectController.bindEditSequenceSubtitles(snapshot(), "", track, 100, 900, 4800), projectController.errorMessage)
        var before = JSON.stringify(snapshot().sequence), dialog = openExport()
        control(dialog.contentItem, "exportIncludeSubtitles").checked = false
        control(dialog.contentItem, "exportIncludeAudio").checked = false
        control(dialog.contentItem, "exportIncludeGraphics").checked = false
        control(dialog.contentItem, "exportIncludeCheckSummary").checked = false
        prepareAndAcknowledge(dialog)
        var check = sequenceExportController.report.deliveryReview
        verify(check.current)
        var ordinary = check.findings.find(row => row.canIgnore)
        verify(ordinary)
        verify(!sequenceExportController.reviewDeliveryFinding(ordinary.id, "ignored", ""))
        verify(sequenceExportController.reviewDeliveryFinding(ordinary.id, "ignored", "已在自然素材外另行复核此合成测试"))
        verify(!sequenceExportController.acknowledged)
        sequenceExportController.setAcknowledged(true)
        var stem = documentExportDirectory + "/delivery-scope-" + Date.now()
        verify(sequenceExportController.exportSubtitlesTo(localUrl(stem + ".srt"), "srt"), sequenceExportController.message)
        verify(sequenceExportController.exportSubtitlesTo(localUrl(stem + ".vtt"), "vtt"), sequenceExportController.message)
        verify(!sequenceExportController.exportSubtitlesTo(localUrl(stem + ".srt"), "srt"))
        verify(sequenceExportController.exportTo(localUrl(stem)))
        tryCompare(sequenceExportController, "busy", false, 120000)
        compare(sequenceExportController.status, "completed", sequenceExportController.message)
        compare(JSON.stringify(snapshot().sequence), before)
        var manifest = accessibilityTestProbe.readLocalJsonObject(stem + ".sceneforge.json")
        verify(manifest.ok); verify(!manifest.object.deliveryReview)
        compare(manifest.object.deliveryScope.subtitles, false)
        compare(manifest.object.deliveryScope.audio, false)
        compare(manifest.object.encodedMedia.audioSampleCount, 48000)
        var sound = accessibilityTestProbe.inspectEncodedAudio(stem + ".mp4")
        verify(sound.ok); verify(sound.peak < 0.0001, "排除声音后仍有可听信号")
        verify(projectController.importSubtitleTrack(stem + ".vtt", "中文", "vtt"), projectController.errorMessage)
        var imported = projectController.subtitleTracks[1].segments[0]
        compare(imported.text, "交付字幕"); compare(imported.startMilliseconds, 100); compare(imported.endMilliseconds, 900)
    }

    function test_cancelDoesNotPublishAnyPart() {
        addKnownVideo()
        var dialog = openExport(); prepareAndAcknowledge(dialog)
        var stem = documentExportDirectory + "/sequence-export-cancel-" + Date.now()
        verify(sequenceExportController.exportTo(localUrl(stem)))
        sequenceExportController.cancel()
        tryCompare(sequenceExportController, "busy", false, 30000)
        compare(sequenceExportController.status, "cancelled", sequenceExportController.message)
        compare(sequenceExportController.outputUrl.toString(), "")
        compare(accessibilityTestProbe.localFileSize(stem + ".mp4"), -1)
        compare(accessibilityTestProbe.localFileSize(stem + ".sceneforge.json"), -1)
        compare(snapshot().sequence.videoTracks[0].clips.length, 1)
    }

    function test_professionalMasters_data() {
        return [{tag: "ProRes422HQ", profile: "prores_422_hq", codec: "prores"},
            {tag: "DNxHRHQX", profile: "dnxhr_hqx", codec: "dnxhd"}]
    }
    function test_professionalMasters(data) {
        addKnownVideo(); addKnownAudio()
        var before = JSON.stringify(snapshot()), dialog = openExport()
        dialog.outputProfile = data.profile
        control(dialog.contentItem, "exportIncludeFileLabel").checked = true
        control(dialog.contentItem, "exportIncludeVisibleLabel").checked = true
        dialog.updatePlan()
        compare(dialog.planView.container, "mov")
        compare(dialog.planView.audioCodec, "PCM 24-bit")
        prepareAndAcknowledge(dialog)
        var stem = documentExportDirectory + "/master-" + data.profile + "-" + Date.now()
        verify(sequenceExportController.exportTo(localUrl(stem)))
        tryCompare(sequenceExportController, "busy", false, 120000)
        compare(sequenceExportController.status, "completed", sequenceExportController.message)
        var result = sequenceExportController.report
        compare(result.container, "mov"); compare(result.videoCodec, data.codec)
        compare(result.audioCodec, "pcm_s24le")
        compare(result.encodedMedia.fileLabelStatus, "read_back_matched")
        compare(JSON.parse(result.encodedMedia.fileLabel).format, "sceneforge.provenance.v1")
        compare(result.visibleLabelStatus, "rendered_all_frames")
        compare(result.encodedMedia.audioSampleCount, 48000)
        compare(result.encodedMedia.videoFrameCount, result.frameCount)
        verify(accessibilityTestProbe.localFileSize(stem + ".mov") > 0)
        compare(JSON.stringify(snapshot()), before)
        verify(projectController.importShotMediaAsset(projectController.shots[0].id, "video", localUrl(stem + ".mov"), "video_reference"),
            projectController.errorMessage)
        var choices = sequenceSourceController.choices(snapshot(), "video")
        verify(choices.length >= 2, "Professional master did not remain available for editing")
    }

    function test_extractedAudioProvenanceFlowsIntoSequenceExport() {
        verify(projectController.importShotMediaAsset(projectController.shots[0].id, "audio", localAudioExportFixture, "audio_other"), projectController.errorMessage)
        var originalAudio = projectController.mediaAssets.find(function(asset) { return asset.mediaType === "audio" })
        verify(originalAudio)
        var manager = findChild(appWindow, "sequenceManagerDialog")
        manager.showManager(version); tryCompare(manager, "opened", true)
        control(manager.contentItem, "openMediaSupport").clicked()
        var support = findChild(appWindow, "mediaSupportDialog"); tryCompare(support, "opened", true)
        var assetChoice = control(support.contentItem, "mediaSupportAsset")
        var assetIndex = support.availableAssets.findIndex(function(asset) { return asset.id === originalAudio.id })
        verify(assetIndex >= 0); assetChoice.currentIndex = assetIndex; assetChoice.activated(assetIndex)
        control(support.contentItem, "inspectMediaStreams").clicked()
        tryCompare(mediaCapabilityController, "busy", false, 15000)
        compare(mediaCapabilityController.status, "completed", mediaCapabilityController.message)
        var streamChoice = control(support.contentItem, "mediaSupportStream")
        streamChoice.currentIndex = 0; streamChoice.activated(0)
        control(support.contentItem, "inspectMediaActual").clicked()
        tryCompare(mediaCapabilityController, "busy", false, 15000)
        compare(mediaCapabilityController.status, "completed", mediaCapabilityController.message)
        verify(control(support.contentItem, "extractMediaAudio").enabled)
        var extractedPath = documentExportDirectory + "/sequence-export-source-extract-" + Date.now() + ".wav"
        var sourceStreamIndex = support.selectedStream
        verify(mediaExtractionController.extractAudio(support.baseline, originalAudio.id, sourceStreamIndex, localUrl(extractedPath)))
        tryCompare(mediaExtractionController, "busy", false, 30000)
        compare(mediaExtractionController.status, "completed", mediaExtractionController.message)
        compare(mediaExtractionController.kind, "audio-float-wav")
        var extractionManifest = accessibilityTestProbe.readLocalJsonObject(extractedPath.replace(/\.wav$/, ".sceneforge.json"))
        verify(extractionManifest.ok)
        compare(extractionManifest.object.sourceAssetId, originalAudio.id)
        compare(extractionManifest.object.sourceSha256, originalAudio.sha256)
        compare(extractionManifest.object.sourceStreamIndex, sourceStreamIndex)
        support.close(); tryCompare(support, "visible", false)
        tryCompare(mediaCapabilityController, "busy", false, 15000)

        verify(projectController.importShotMediaAsset(projectController.shots[0].id, "audio", localUrl(extractedPath), "audio_other"), projectController.errorMessage)
        var extractedAudio = projectController.mediaAssets.find(function(asset) {
            return asset.mediaType === "audio" && asset.sha256 === extractionManifest.object.outputSha256
        })
        verify(extractedAudio)
        var traced = projectController.trustAssetSnapshot("media:" + extractedAudio.id)
        verify(traced.ready)
        verify(traced.asset.sourceAssets.some(item => item.key === "media:" + originalAudio.id))
        var extractedChoice = sequenceSourceController.choices(snapshot(), "audio").find(function(choice) { return choice.assetId === extractedAudio.id })
        verify(extractedChoice)
        var audioTrack = snapshot().sequence.audioTracks[0]
        verify(sequenceSourceController.add(snapshot(), audioTrack.id, extractedChoice.key, 0, 0))
        tryCompare(sequenceSourceController, "busy", false, 30000)
        compare(sequenceSourceController.status, "completed", sequenceSourceController.message)
        addKnownVideo()
        manager.refresh(version)

        var before = JSON.stringify(snapshot()), dialog = openExport()
        prepareAndAcknowledge(dialog)
        var stem = documentExportDirectory + "/sequence-export-extracted-audio-" + Date.now()
        verify(sequenceExportController.exportTo(localUrl(stem)))
        tryCompare(sequenceExportController, "busy", false, 120000)
        compare(sequenceExportController.status, "completed", sequenceExportController.message)
        var manifest = accessibilityTestProbe.readLocalJsonObject(stem + ".sceneforge.json")
        verify(manifest.ok)
        var exportedSource = manifest.object.sources.find(function(source) { return source.assetId === extractedAudio.id })
        verify(exportedSource)
        compare(exportedSource.sourceSha256, extractionManifest.object.outputSha256)
        compare(exportedSource.sourceName, extractionManifest.object.outputName)
        compare(extractionManifest.object.sourceAssetId, originalAudio.id)
        compare(extractionManifest.object.sourceSha256, originalAudio.sha256)
        verify(extractionManifest.object.outputSha256 !== originalAudio.sha256)
        compare(JSON.stringify(snapshot()), before)
    }

    function test_exportProvenanceIncludesUsedVisualImage() {
        verify(projectController.importShotMediaAsset(projectController.shots[0].id, "video", localRec709VideoFixture, "video_reference"), projectController.errorMessage)
        var videoAsset = projectController.mediaAssets.find(function(asset) { return asset.mediaType === "video" })
        verify(videoAsset)
        var manager = findChild(appWindow, "sequenceManagerDialog")
        manager.showManager(version); tryCompare(manager, "opened", true)
        control(manager.contentItem, "openMediaSupport").clicked()
        var support = findChild(appWindow, "mediaSupportDialog"); tryCompare(support, "opened", true)
        var assetChoice = control(support.contentItem, "mediaSupportAsset")
        var assetIndex = support.availableAssets.findIndex(function(asset) { return asset.id === videoAsset.id })
        verify(assetIndex >= 0); assetChoice.currentIndex = assetIndex; assetChoice.activated(assetIndex)
        control(support.contentItem, "inspectMediaStreams").clicked()
        tryCompare(mediaCapabilityController, "busy", false, 15000)
        compare(mediaCapabilityController.status, "completed", mediaCapabilityController.message)
        var streamChoice = control(support.contentItem, "mediaSupportStream")
        streamChoice.currentIndex = 0; streamChoice.activated(0)
        control(support.contentItem, "inspectMediaActual").clicked()
        tryCompare(mediaCapabilityController, "busy", false, 15000)
        compare(mediaCapabilityController.status, "completed", mediaCapabilityController.message)
        verify(control(support.contentItem, "extractMediaFrame").enabled)
        var extractedFramePath = documentExportDirectory + "/sequence-export-visual-frame-" + Date.now() + ".png"
        var sourceStreamIndex = support.selectedStream
        verify(mediaExtractionController.extractFrame(support.baseline, videoAsset.id, sourceStreamIndex, 5, localUrl(extractedFramePath)))
        tryCompare(mediaExtractionController, "busy", false, 30000)
        compare(mediaExtractionController.status, "completed", mediaExtractionController.message)
        var extractionManifest = accessibilityTestProbe.readLocalJsonObject(extractedFramePath.replace(/\.png$/, ".sceneforge.json"))
        verify(extractionManifest.ok)
        compare(extractionManifest.object.sourceAssetId, videoAsset.id)
        compare(extractionManifest.object.sourceSha256, videoAsset.sha256)
        compare(extractionManifest.object.sourceStreamIndex, sourceStreamIndex)
        support.close(); tryCompare(support, "visible", false)
        tryCompare(mediaCapabilityController, "busy", false, 15000)

        verify(projectController.createVisualReference(projectController.scenes[0].id), projectController.errorMessage)
        var referenceId = projectController.visualReferences[0].id
        verify(projectController.importVisualImage(projectController.visualReferenceSnapshot(referenceId), localUrl(extractedFramePath),
            {source:extractionManifest.object.outputName, rightsStatus:"owned", status:"accepted"}), projectController.errorMessage)
        var image = projectController.visualReferences[0].assets[0]
        compare(image.sha256, extractionManifest.object.outputSha256)
        verify(projectController.addEditSequenceTrack(snapshot(), "graphic", "导出叠加图"), projectController.errorMessage)
        var sequence = snapshot(), graphicTrack = sequence.sequence.graphicTracks[0]
        verify(projectController.saveEditSequenceGraphic(sequence, graphicTrack.id, "", {
            name:"已核验来源图片", kind:"image", start:"0", end:"25", mode:"frames", x:0, y:0, width:1, height:1,
            color:"#FFFFFFFF", text:"", fontFamily:"", fontSize:.08, bold:false, alignment:"center",
            image:{referenceId:referenceId, assetId:image.id, sha256:image.sha256, allowUntaggedSRgb:true, opacity:1}
        }), projectController.errorMessage)
        addKnownVideo()
        var before = JSON.stringify(snapshot()), dialog = openExport()
        prepareAndAcknowledge(dialog)
        var stem = documentExportDirectory + "/sequence-export-visual-provenance-" + Date.now()
        verify(sequenceExportController.exportTo(localUrl(stem)))
        tryCompare(sequenceExportController, "busy", false, 120000)
        compare(sequenceExportController.status, "completed", sequenceExportController.message)
        var manifest = accessibilityTestProbe.readLocalJsonObject(stem + ".sceneforge.json")
        verify(manifest.ok)
        var source = manifest.object.sources.find(function(item) { return item.assetId === image.id && item.mediaType === "image" })
        verify(source, "成片来源清单缺少实际叠加的视觉图片")
        compare(source.sourceSha256, image.sha256)
        compare(source.sourceName, extractionManifest.object.outputName)
        compare(source.sourceMode, "original")
        compare(source.rightsStatus, "owned")
        compare(extractionManifest.object.sourceAssetId, videoAsset.id)
        compare(extractionManifest.object.sourceSha256, videoAsset.sha256)
        compare(JSON.stringify(snapshot()), before)
    }

    function test_audioMixExportsAsPcmWavWithProvenanceAndNoOverwrite() {
        addKnownAudio()
        var before = JSON.stringify(snapshot()), dialog = openExport()
        verify(dialog.planReady)
        compare(dialog.planView.audioSampleCount, 48000)
        prepareAndAcknowledge(dialog)
        var button = control(dialog.contentItem, "chooseSequenceAudioExportDestination")
        verify(button && button.visible && button.enabled)

        var stem = documentExportDirectory + "/sequence-audio-export-" + Date.now()
        var outputPath = stem + ".wav"
        verify(sequenceExportController.exportAudioTo(localUrl(stem)))
        tryCompare(sequenceExportController, "busy", false, 120000)
        compare(sequenceExportController.status, "completed", sequenceExportController.message)
        var result = sequenceExportController.report
        var outputDigest = result.outputSha256
        compare(result.container, "wav"); compare(result.audioCodec, "pcm_s16le")
        compare(result.audioSampleRate, 48000); compare(result.audioChannels, 2)
        compare(result.audioSampleCount, 48000); compare(result.audioDataBytes, 48000 * 2 * 2)
        compare(result.published, true)
        var inspection = accessibilityTestProbe.inspectPcmWav(outputPath)
        verify(inspection.ok, "PCM WAV 结构或 FFmpeg 独立解码失败")
        compare(inspection.sampleRate, 48000); compare(inspection.channels, 2)
        compare(inspection.bitsPerSample, 16); compare(inspection.sampleCount, 48000)
        verify(inspection.nonZeroSamples > 0, "已添加的非静音轨道未出现在混音中")

        var manifestPath = stem + ".sceneforge.json"
        var manifest = accessibilityTestProbe.readLocalJsonObject(manifestPath)
        verify(manifest.ok)
        compare(manifest.object.container, "wav"); compare(manifest.object.audioCodec, "pcm_s16le")
        compare(manifest.object.outputSha256, result.outputSha256)
        compare(manifest.object.audioSampleCount, 48000)
        verify(manifest.object.sources.length > 0)
        verify(manifest.object.sources.some(function(source) { return source.sourceSha256 && source.sourceSha256.length === 64 }))
        verify(!Object.prototype.hasOwnProperty.call(manifest.object, "published"))
        compare(JSON.stringify(snapshot()), before)

        var originalBytes = accessibilityTestProbe.localFileSize(outputPath)
        verify(originalBytes > 44)
        dialog.showExport(snapshot()); prepareAndAcknowledge(dialog)
        verify(!sequenceExportController.exportAudioTo(localUrl(outputPath)))
        verify(sequenceExportController.message.indexOf("不会覆盖") >= 0)
        compare(accessibilityTestProbe.localFileSize(outputPath), originalBytes)
        compare(accessibilityTestProbe.readLocalJsonObject(manifestPath).object.outputSha256, outputDigest)
        compare(JSON.stringify(snapshot()), before)
    }

    function test_cancelAudioExportDoesNotPublishAnyPart() {
        addKnownAudio()
        var dialog = openExport(); prepareAndAcknowledge(dialog)
        var stem = documentExportDirectory + "/sequence-audio-cancel-" + Date.now()
        verify(sequenceExportController.exportAudioTo(localUrl(stem)))
        sequenceExportController.cancel()
        tryCompare(sequenceExportController, "busy", false, 30000)
        compare(sequenceExportController.status, "cancelled", sequenceExportController.message)
        compare(sequenceExportController.outputUrl.toString(), "")
        compare(accessibilityTestProbe.localFileSize(stem + ".wav"), -1)
        compare(accessibilityTestProbe.localFileSize(stem + ".sceneforge.json"), -1)
        compare(projectController.editSequenceSnapshot(version).sequence.audioTracks[0].clips.length, 1)
    }

    function test_pqSourceExportsAsCheckedRec709() {
        if (!localHdrVideoFixture || !localHdrVideoFixture.toString()) skip("未配置已验证的本机 FFmpeg 测试编码器")
        addHdrVideo()
        var before = JSON.stringify(snapshot()), dialog = openExport()
        prepareAndAcknowledge(dialog)
        verify(sequenceExportController.report.compatibility.requiresConfirmation)
        verify(sequenceExportController.report.compatibility.sources.some(function(source) { return source.status === "limited" }))
        compare(JSON.stringify(snapshot()), before)

        var stem = documentExportDirectory + "/sequence-export-pq-rec709-" + Date.now()
        verify(sequenceExportController.exportTo(localUrl(stem)))
        tryCompare(sequenceExportController, "busy", false, 120000)
        compare(sequenceExportController.status, "completed", sequenceExportController.message)
        var result = sequenceExportController.report
        compare(result.encodedMedia.videoFrameCount, 30)
        compare(result.encodedMedia.colorSpace, "bt709")
        compare(result.encodedMedia.colorPrimaries, "bt709")
        compare(result.encodedMedia.colorTransfer, "bt709")
        var outputFrame = accessibilityTestProbe.decodeVideoFramePng(stem + ".mp4",
            documentImportScreenshotPath + ".sequence-export-pq-rec709.png")
        verify(outputFrame.ok, "导出后第一帧无法独立解码为 PNG")
        compare(outputFrame.width, 320); compare(outputFrame.height, 180)
        verify(outputFrame.maximumLuma - outputFrame.minimumLuma > 20, JSON.stringify(outputFrame))
        verify(outputFrame.meanRed + outputFrame.meanGreen + outputFrame.meanBlue > 30, JSON.stringify(outputFrame))
        compare(result.sources.length, 1)
        compare(result.sources[0].sourceMode, "original")
        var manifest = accessibilityTestProbe.readLocalJsonObject(stem + ".sceneforge.json")
        verify(manifest.ok)
        compare(manifest.object.encodedMedia.colorTransfer, "bt709")
        compare(manifest.object.sources[0].sourceMode, "original")
        compare(manifest.object.sources[0].sourceSha256, result.sources[0].sourceSha256)
        compare(JSON.stringify(snapshot()), before)
    }

    function test_exportResolvesProxyPreviewBackToOriginal() {
        addKnownVideo()
        var baseline = snapshot(), clipsBefore = JSON.stringify(baseline.sequence.videoTracks[0].clips)
        var assets = videoProxyController.assets(baseline)
        compare(assets.length, 1)
        verify(videoProxyController.inspect(baseline, assets[0].id, 0, 320))
        tryCompare(videoProxyController, "busy", false, 30000)
        compare(videoProxyController.status, "review", videoProxyController.message)
        verify(videoProxyController.generate(true))
        tryCompare(videoProxyController, "busy", false, 30000)
        compare(videoProxyController.report.state, "ready", videoProxyController.message)

        verify(sequencePreviewController.start(snapshot(), 0, 25, 320, false, true))
        tryCompare(sequencePreviewController, "busy", false, 45000)
        compare(sequencePreviewController.status, "completed", sequencePreviewController.message)
        compare(sequencePreviewController.report.videoSourceMode, "proxy")
        compare(sequencePreviewController.report.videoProxies.length, 1)
        compare(JSON.stringify(snapshot().sequence.videoTracks[0].clips), clipsBefore)

        var dialog = openExport()
        prepareAndAcknowledge(dialog)
        var stem = documentExportDirectory + "/sequence-export-original-after-proxy-" + Date.now()
        verify(sequenceExportController.exportTo(localUrl(stem)))
        tryCompare(sequenceExportController, "busy", false, 120000)
        compare(sequenceExportController.status, "completed", sequenceExportController.message)
        var result = sequenceExportController.report
        compare(result.sources.length, 1)
        compare(result.sources[0].sourceMode, "original")
        compare(result.sources[0].sourceSha256.length, 64)
        var manifest = accessibilityTestProbe.readLocalJsonObject(stem + ".sceneforge.json")
        verify(manifest.ok)
        compare(manifest.object.sources[0].sourceMode, "original")
        compare(manifest.object.sources[0].sourceSha256, result.sources[0].sourceSha256)
        compare(JSON.stringify(snapshot().sequence.videoTracks[0].clips), clipsBefore)
    }
}
