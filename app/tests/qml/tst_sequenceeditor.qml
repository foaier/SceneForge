import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "SequenceEditorWorkflow"
    when: windowShown
    property var appWindow: null
    Component { id: mainComponent; SceneForgeApp.Main { visible: true; width: 1100; height: 820 } }
    function control(item, name) {
        var found = findChild(item, name)
        if (found) return found
        if (item.objectName === name) return item
        for (var child of (item.children || [])) { found = control(child, name); if (found) return found }
        return null
    }
    function init() {
        failOnWarning(/file:.*Sequence.*Dialog.qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/sequence-editor-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("多镜头剪辑", "", "series")); verify(projectController.createScene())
        verify(projectController.createShot(projectController.scenes[0].id))
        verify(projectController.importShotMediaAsset(projectController.shots[0].id, "audio", localWaveFixture, "audio_other"))
        appWindow = mainComponent.createObject(null); verify(appWindow !== null)
        appWindow.requestActivate(); tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        sequencePreviewController.cancel(); tryCompare(sequencePreviewController, "busy", false, 15000); sequencePreviewController.reset()
        sequenceSourceController.cancel(); tryCompare(sequenceSourceController, "busy", false, 10000)
        if (appWindow) appWindow.destroy()
        appWindow = null
        projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }
    function openManager() {
        control(appWindow.contentItem, "openSequenceManager").clicked()
        var manager = findChild(appWindow, "sequenceManagerDialog"); tryCompare(manager, "opened", true)
        return manager
    }
    function create(manager) {
        control(manager.contentItem, "newSequence").clicked()
        var dialog = findChild(appWindow, "newSequenceDialog"); tryCompare(dialog, "opened", true)
        control(dialog.contentItem, "newSequenceName").text = "第一集 · 剪辑甲"
        control(dialog.footer, "confirmNewSequence").clicked(); tryCompare(dialog, "visible", false)
        verify(manager.sequence.versionId); compare(manager.sequence.name, "第一集 · 剪辑甲")
    }
    function openSource(manager) {
        control(manager.contentItem, "addSequenceSource_" + manager.sequence.audioTracks[0].id).clicked()
        var dialog = findChild(appWindow, "sequenceSourceDialog"); tryCompare(dialog, "opened", true)
        compare(control(dialog.contentItem, "sequenceSourceChoice").count, 1)
        return dialog
    }
    function add(manager) {
        if (!sequenceProbeAvailable) skip("本机未配置实际媒体探测工作进程")
        var dialog = openSource(manager)
        control(dialog.footer, "confirmSequenceSource").clicked()
        tryCompare(dialog, "visible", false); tryCompare(sequenceSourceController, "busy", false, 15000)
        compare(sequenceSourceController.status, "completed", sequenceSourceController.message)
        compare(manager.sequence.audioTracks[0].clips.length, 1)
    }
    function openClip(manager) {
        var clip = manager.sequence.audioTracks[0].clips[0]
        control(manager.contentItem, "editSequenceClip_" + clip.id).clicked()
        var dialog = findChild(appWindow, "sequenceClipDialog"); tryCompare(dialog, "opened", true)
        return dialog
    }
    function test_toolTabsKeepPreviewAndExportAvailable() {
        const manager = openManager()
        create(manager)
        const tabs = control(manager.contentItem, "sequenceToolTabs")
        const actions = ["openSequenceCut", "openSequenceVideoEffects", "openSequenceFormat", "openSequenceGroups"]
        for (let index = 0; index < actions.length; ++index) {
            verify(waitForRendering(tabs.itemAt(index)))
            mouseClick(tabs.itemAt(index))
            tryCompare(tabs, "currentIndex", index)
            for (let i = 0; i < actions.length; ++i)
                compare(control(manager.contentItem, actions[i]).visible, i === index)
            verify(control(manager.contentItem, "openSequencePreview").visible)
            verify(control(manager.contentItem, "openSequenceExport").visible)
        }
    }
    function test_previewSeekStepAndLoop() {
        if (!sequencePlaybackAvailable) skip("本机未配置实际声音和画面工作进程")
        var manager = openManager(); create(manager); add(manager)
        var dialog = preview(manager)
        var loop = control(dialog.contentItem, "loopSequencePreview"); loop.checked = true; loop.toggled()
        control(dialog.footer, "startSequencePreview").clicked()
        tryCompare(sequencePreviewController, "status", "playing", 30000)
        sequencePreviewController.pause(true)
        var mode = control(dialog.contentItem, "sequencePreviewPositionMode"); mode.currentIndex = 1
        control(dialog.contentItem, "sequencePreviewSeekPosition").text = "00:00:00:05"
        control(dialog.contentItem, "seekSequencePreview").clicked(); tryCompare(sequencePreviewController, "positionFrame", 5, 5000)
        control(dialog.contentItem, "nextSequenceFrame").clicked(); tryCompare(sequencePreviewController, "positionFrame", 6, 5000)
        compare(sequencePreviewController.status, "paused")
        control(dialog.contentItem, "previousSequenceFrame").clicked(); tryCompare(sequencePreviewController, "positionFrame", 5, 5000)
        mode.currentIndex = 2; control(dialog.contentItem, "sequencePreviewSeekPosition").text = "00:00:00;05"
        control(dialog.contentItem, "seekSequencePreview").clicked(); verify(dialog.localError.length > 0)
        compare(sequencePreviewController.positionFrame, 5)
        mode.currentIndex = 1
        control(dialog.contentItem, "sequencePreviewSeekPosition").text = "00:00:00:05"
        control(dialog.contentItem, "seekSequencePreview").clicked()
        for (var name of ["sequencePreviewPositionMode", "sequencePreviewSeekPosition", "loopSequencePreview"]) {
            var item = control(dialog.contentItem, name)
            verify(accessibilityTestProbe.accessibleState(item).name.length > 0, name)
            item.forceActiveFocus(); tryCompare(item, "activeFocus", true)
        }
        var scroll = control(dialog.contentItem, "sequencePreviewScroll")
        tryVerify(function() {
            var point = loop.mapToItem(scroll, 0, 0)
            return point.y >= 0 && point.y + loop.height <= scroll.height
        })
        waitForRendering(appWindow.contentItem)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".sequence-navigation.png").saved)
        var offset = scroll.contentItem.contentY
        sequencePreviewController.pause(false)
        wait(100)
        compare(scroll.contentItem.contentY, offset)
        sequencePreviewController.pause(true)
        loop.checked = false; loop.toggled()
        control(dialog.footer, "stopSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 15000)
        compare(sequencePreviewController.status, "cancelled")
        dialog.close()
    }
    function test_creationAndIndependentVersion() {
        var manager = openManager(); create(manager)
        var original = manager.sequence.versionId
        control(manager.contentItem, "addSequenceAudioTrack").clicked(); compare(manager.sequence.audioTracks.length, 2)
        control(manager.contentItem, "copySequence").clicked(); verify(manager.sequence.versionId !== original)
        compare(projectController.editSequences.length, 2); compare(manager.sequence.parentVersionId, original)
        var path = projectController.currentProjectPath, version = manager.sequence.versionId
        manager.close(); verify(projectController.closeProject()); verify(projectController.openProject(path))
        compare(projectController.editSequences.length, 2)
        compare(projectController.editSequenceSnapshot(version).sequence.audioTracks.length, 2)
    }
    function test_actualSourceAndClipEdits() {
        var manager = openManager(); create(manager); add(manager)
        var dialog = openClip(manager)
        control(dialog.contentItem, "sequenceClipIn").text = "1600"
        control(dialog.contentItem, "sequenceClipOut").text = "8000"
        control(dialog.contentItem, "sequenceClipStart").text = "48000"
        control(dialog.contentItem, "sequenceClipGain").text = "-3"
        control(dialog.footer, "saveSequenceClip").clicked(); tryCompare(dialog, "visible", false)
        var clip = manager.sequence.audioTracks[0].clips[0]
        compare(clip.sourceIn, 1600); compare(clip.sourceOut, 8000); compare(clip.startSample, 48000); compare(clip.gainDb, -3)
        waitForRendering(appWindow.contentItem)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".sequence-editor.png").saved)
        var path = projectController.currentProjectPath, version = manager.sequence.versionId
        manager.close(); verify(projectController.closeProject()); verify(projectController.openProject(path))
        compare(projectController.editSequenceSnapshot(version).sequence.audioTracks[0].clips[0].startSample, 48000)
    }
    function test_invalidAndStaleDraftKept() {
        var manager = openManager(); create(manager); add(manager)
        var dialog = openClip(manager), before = JSON.stringify(manager.sequence)
        var field = control(dialog.contentItem, "sequenceClipOut")
        field.text = "999999"; control(dialog.footer, "saveSequenceClip").clicked()
        verify(dialog.visible); verify(dialog.localError.length > 0); compare(field.text, "999999")
        compare(JSON.stringify(manager.sequence), before)
        field.text = "6400"
        verify(projectController.renameEditSequence(manager.baseline, "其他窗口修改"))
        control(dialog.footer, "saveSequenceClip").clicked(); verify(dialog.visible)
        verify(dialog.localError.indexOf("变化") >= 0); compare(field.text, "6400")
        compare(projectController.editSequences[0].audioTracks[0].clips[0].sourceOut, 12800)
        dialog.close(); control(manager.contentItem, "refreshSequence").clicked(); compare(manager.sequence.name, "其他窗口修改")
    }
    function test_sourceBlankAndCancellation() {
        var manager = openManager(); create(manager)
        var dialog = openSource(manager)
        control(dialog.contentItem, "sequenceSourceStart").text = ""
        control(dialog.footer, "confirmSequenceSource").clicked(); verify(dialog.visible); verify(!sequenceSourceController.busy)
        if (!sequenceProbeAvailable) skip("本机未配置实际媒体探测工作进程")
        control(dialog.contentItem, "sequenceSourceStart").text = "0"
        control(dialog.footer, "confirmSequenceSource").clicked(); verify(sequenceSourceController.busy)
        manager.close(); tryCompare(sequenceSourceController, "busy", false, 15000)
        compare(sequenceSourceController.status, "cancelled"); compare(projectController.editSequences[0].audioTracks[0].clips.length, 0)
    }
    function test_closeCancelsBeforeExit() {
        if (!sequenceProbeAvailable) skip("本机未配置实际媒体探测工作进程")
        var manager = openManager(); create(manager); var dialog = openSource(manager)
        control(dialog.footer, "confirmSequenceSource").clicked(); verify(sequenceSourceController.busy)
        appWindow.close(); verify(appWindow.visible)
        tryCompare(sequenceSourceController, "busy", false, 15000); compare(sequenceSourceController.status, "cancelled")
        compare(projectController.editSequences[0].audioTracks[0].clips.length, 0)
    }
    function test_keyboardAtMinimumWindowSize() {
        var manager = openManager(); create(manager); add(manager)
        appWindow.width = appWindow.minimumWidth; appWindow.height = appWindow.minimumHeight
        tryCompare(appWindow, "width", appWindow.minimumWidth)
        tryCompare(appWindow, "height", appWindow.minimumHeight)
        var dialog = openClip(manager)
        for (var name of ["sequenceClipIn", "sequenceClipOut", "sequenceClipStart", "sequenceClipGain", "sequenceClipMuted"]) {
            var item = control(dialog.contentItem, name)
            var state = accessibilityTestProbe.accessibleState(item)
            verify(state.name.length > 0, name)
            item.forceActiveFocus(); tryCompare(item, "activeFocus", true); wait(30)
            var pos = item.mapToItem(dialog.contentItem, 0, 0)
            verify(pos.y >= -1 && pos.y + item.height <= dialog.contentItem.height + 1, name + "未滚入可见区域")
        }
        keyClick(Qt.Key_Escape); tryCompare(dialog, "visible", false)
        verify(manager.visible); keyClick(Qt.Key_Escape); tryCompare(manager, "visible", false)
    }
    function preview(manager) {
        control(manager.contentItem, "openSequencePreview").clicked()
        var dialog = findChild(appWindow, "sequencePreviewDialog"); tryCompare(dialog, "opened", true)
        return dialog
    }
    function test_previewRangePlaybackAndInvalidation() {
        if (!sequencePlaybackAvailable) skip("本机未配置实际序列播放工作进程")
        var manager = openManager(); create(manager); add(manager); var dialog = preview(manager)
        compare(dialog.previewPlan.endFrame, 20); compare(dialog.previewPlan.width, 640)
        control(dialog.footer, "startSequencePreview").clicked()
        tryCompare(sequencePreviewController, "busy", false, 30000)
        compare(sequencePreviewController.status, "completed", sequencePreviewController.message)
        compare(sequencePreviewController.report.playedSamples, 38400); verify(sequencePreviewController.frameAvailable)
        var audioFindings = sequencePreviewController.report.audioSignalAnalysis.findings
        verify(audioFindings.some(function(item) { return item.rule === "silent" }))
        verify(control(dialog.contentItem, "sequenceAudioSignalDisclaimer").visible)
        compare(sequencePreviewController.report.videoFrameAnalysis.state, "complete")
        compare(sequencePreviewController.report.videoFrameAnalysis.analyzedFrames, 20)
        verify(control(dialog.contentItem, "sequenceVideoFrameAnalysisDisclaimer").visible)
        var videoFindings = sequencePreviewController.report.videoFrameAnalysis.findings
        var blackFrame = videoFindings.find(function(item) { return item.rule === "near_black" })
        verify(!!blackFrame)
        var blackFindingIndex = videoFindings.findIndex(function(item) { return item.rule === "near_black" })
        var pictureGap = videoFindings.find(function(item) { return item.rule === "picture_gap" })
        verify(!!pictureGap)
        compare(pictureGap.firstFrame, 0); compare(pictureGap.endFrame, 20)
        var pictureGapFrame = pictureGap.sequenceFrame
        var pictureGapIndex = videoFindings.findIndex(function(item) { return item.rule === "picture_gap" })
        control(dialog.contentItem, "locateSequenceVideoFinding_" + blackFindingIndex).clicked()
        tryCompare(sequencePreviewController, "busy", false, 30000)
        compare(sequencePreviewController.report.firstFrame, blackFrame.sequenceFrame)
        compare(sequencePreviewController.report.endFrame, blackFrame.sequenceFrame + 1)
        verify(control(dialog.contentItem, "locateSequenceVideoFinding_" + pictureGapIndex) !== null)
        control(dialog.contentItem, "locateSequenceVideoFinding_" + pictureGapIndex).clicked()
        tryCompare(sequencePreviewController, "busy", false, 30000)
        compare(sequencePreviewController.report.firstFrame, pictureGapFrame)
        compare(sequencePreviewController.report.endFrame, pictureGapFrame + 1)
        var issue = audioFindings[0]
        control(dialog.contentItem, "locateSequenceAudioFinding_0").clicked()
        tryCompare(sequencePreviewController, "busy", false, 30000)
        compare(sequencePreviewController.report.firstFrame, issue.sequenceFrame)
        compare(sequencePreviewController.report.endFrame, issue.sequenceFrame + 1)
        var image = control(dialog.contentItem, "sequencePictureArea"); verify(image.visible)
        waitForRendering(appWindow.contentItem)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".sequence-preview.png").saved)
        var first = control(dialog.contentItem, "sequencePreviewFirst")
        first.text = "30"; first.textEdited(); verify(!dialog.previewPlan.ready); verify(!sequencePreviewController.frameAvailable)
        first.text = "5"; first.textEdited(); control(dialog.contentItem, "sequencePreviewLast").text = "15"
        control(dialog.footer, "startSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 30000)
        compare(sequencePreviewController.status, "completed", sequencePreviewController.message)
        compare(sequencePreviewController.report.playedSamples, 19200)
        verify(projectController.renameEditSequence(manager.baseline, "预览后修改"))
        verify(dialog.stale); verify(!sequencePreviewController.frameAvailable); verify(!sequencePreviewController.report.playbackCompleted)
    }
    function test_missingMediaCanLocateTrackFrameAndOpenClipEditor() {
        if (!sequenceProbeAvailable) skip("本机未配置实际媒体探测工作进程")
        var manager = openManager(); create(manager); add(manager)
        var track = manager.sequence.audioTracks[0], clip = track.clips[0]
        var issue = {clipId:clip.id, trackId:track.id, trackName:track.name, assetId:clip.source.assetId,
            assetName:"缺失素材.wav", mediaType:"audio", sequenceFrame:5, status:"missing", message:"素材文件缺失：缺失素材.wav。"}
        var dialog = preview(manager), plan = JSON.parse(JSON.stringify(dialog.previewPlan))
        plan.missingMediaIssues = [issue]; dialog.previewPlan = plan
        verify(control(dialog.contentItem, "sequencePreviewMissingMediaSummary").visible)
        control(dialog.contentItem, "locateMissingSequenceMedia_0").clicked()
        tryCompare(dialog, "visible", false)
        compare(manager.reviewTargetTrackId, track.id); compare(manager.reviewTargetClipId, clip.id); compare(manager.reviewTargetFrame, 5)
        verify(control(manager.contentItem, "sequenceReviewTargetLocation").visible)
        verify(control(manager.contentItem, "sequenceReviewTargetClip_" + clip.id) !== null)
        verify(control(manager.contentItem, "sequenceReviewTargetPlayhead_" + track.id).visible)

        dialog = preview(manager); plan = JSON.parse(JSON.stringify(dialog.previewPlan))
        plan.missingMediaIssues = [issue]; dialog.previewPlan = plan
        control(dialog.contentItem, "editMissingSequenceMedia_0").clicked()
        tryCompare(dialog, "visible", false)
        var editor = findChild(appWindow, "sequenceClipDialog"); tryCompare(editor, "opened", true)
        compare(editor.mediaType, "audio"); compare(editor.clipData.id, clip.id)
        compare(editor.reviewTrackName, track.name); compare(editor.reviewFrame, 5)
        verify(control(editor.contentItem, "sequenceClipReviewLocation").visible)
    }
    function test_aspectRatioFindingJumpsToVideoClip() {
        if (!sequencePlaybackAvailable || !sequenceProbeAvailable) skip("本机未配置实际序列媒体工作进程")
        var manager = openManager(); create(manager); add(manager)
        verify(projectController.importShotMediaAsset(projectController.shots[0].id, "video", localRec709VideoFixture, "picture"), projectController.errorMessage)
        manager.refresh()
        var choices = sequenceSourceController.choices(manager.baseline, "video")
        compare(choices.length, 1)
        var videoTrack = manager.sequence.videoTracks[0]
        verify(sequenceSourceController.add(manager.baseline, videoTrack.id, choices[0].key, 0, 0))
        tryCompare(sequenceSourceController, "busy", false, 15000)
        compare(sequenceSourceController.status, "completed", sequenceSourceController.message)
        manager.refresh()
        var clipId = manager.sequence.videoTracks[0].clips[0].id
        var dialog = preview(manager)
        control(dialog.footer, "startSequencePreview").clicked()
        tryCompare(sequencePreviewController, "busy", false, 30000)
        compare(sequencePreviewController.status, "completed", sequencePreviewController.message)
        var findings = sequencePreviewController.report.videoFrameAnalysis.findings
        var index = findings.findIndex(function(item) { return item.rule === "aspect_ratio_risk" })
        verify(index >= 0)
        verify(findings[index].requiresHumanReview)
        verify(findings[index].editTargets.some(function(target) { return target.clipId === clipId && target.mediaType === "video" }))
        var method = control(dialog.contentItem, "sequenceContextAnalysisMethod")
        verify(method.visible); verify(method.text.indexOf("0.5%") >= 0); verify(method.text.indexOf("±2") >= 0)
        verify(control(dialog.contentItem, "sequenceVideoFrameAnalysisDisclaimer").text.indexOf("實際字形") >= 0
            || control(dialog.contentItem, "sequenceVideoFrameAnalysisDisclaimer").text.indexOf("实际字形") >= 0)
        control(dialog.contentItem, "editSequenceVideoFinding_" + index + "_" + clipId).clicked()
        tryCompare(dialog, "visible", false)
        var editor = findChild(appWindow, "sequenceClipDialog"); tryCompare(editor, "opened", true)
        compare(editor.mediaType, "video"); compare(editor.clipData.id, clipId)
    }
    function test_subtitleGraphicFindingJumpsToBothEditors() {
        if (!sequencePlaybackAvailable) skip("本机未配置实际序列画面工作进程")
        var manager = openManager(); create(manager); add(manager)
        verify(projectController.saveDialogueLine(projectController.newDialogueSnapshot("", "", ""),
            {text:"<检查框重叠字幕>", language:"中文", speakerKind:"narration", characterId:"", delivery:{}}, false))
        var line = projectController.dialogueLines[0].id
        verify(dialogueAudioController.importRecording(line, localWaveFixture, "配音", "原创静音样例", "authorized", "自有样例"))
        tryCompare(dialogueAudioController, "busy", false, 10000)
        var candidate = projectController.dialogueAudioSnapshot(line).candidates[0].id
        verify(projectController.editDialogueAudio(projectController.dialogueAudioSnapshot(line), candidate, {status:"accepted"}))
        verify(projectController.createSubtitleFromDialogue(projectController.dialogueAudioSnapshot(line)))
        manager.refresh()
        verify(sequenceSourceController.add(manager.baseline, manager.sequence.audioTracks[0].id, "dialogue:" + line + ":" + candidate, 0, 0))
        tryCompare(sequenceSourceController, "busy", false, 15000); compare(sequenceSourceController.status, "completed", sequenceSourceController.message)
        manager.refresh()
        verify(projectController.addEditSequenceTrack(manager.baseline, "graphic", "文字标题"), projectController.errorMessage)
        manager.refresh()
        var graphicTrack = manager.sequence.graphicTracks[0]
        var graphicValues = {name:"下三分之一标题", kind:"text", start:"0", end:"20", mode:"frames", x:.2, y:.82,
            width:.4, height:.06, color:"#FFFFFFFF", text:"标题", fontFamily:"Microsoft YaHei", fontSize:.08, bold:false, alignment:"center"}
        verify(projectController.saveEditSequenceGraphic(manager.baseline, graphicTrack.id, "", graphicValues), projectController.errorMessage)
        manager.refresh()
        control(manager.contentItem, "openSequenceSubtitles").clicked()
        var subtitleEditor = findChild(appWindow, "sequenceSubtitleDialog"); tryCompare(subtitleEditor, "opened", true)
        control(subtitleEditor.footer, "saveSequenceSubtitleBinding").clicked(); tryCompare(subtitleEditor, "visible", false)
        manager.refresh()
        var bindingId = manager.sequence.subtitleBindings[0].id
        var graphicClipId = manager.sequence.graphicTracks[0].clips[0].id
        var dialog = preview(manager)
        control(dialog.footer, "startSequencePreview").clicked()
        tryCompare(sequencePreviewController, "busy", false, 30000)
        compare(sequencePreviewController.status, "completed", sequencePreviewController.message)
        var findings = sequencePreviewController.report.videoFrameAnalysis.findings
        var index = findings.findIndex(function(item) { return item.rule === "subtitle_graphic_overlap_risk" })
        verify(index >= 0)
        verify(findings[index].editTargets.some(function(target) { return target.clipId === bindingId && target.mediaType === "subtitle" }))
        verify(findings[index].editTargets.some(function(target) { return target.clipId === graphicClipId && target.mediaType === "graphic" }))
        control(dialog.contentItem, "editSequenceVideoFinding_" + index + "_" + graphicClipId).clicked()
        tryCompare(dialog, "visible", false)
        var graphicsEditor = findChild(appWindow, "sequenceGraphicsDialog"); tryCompare(graphicsEditor, "opened", true)
        compare(graphicsEditor.clipId, graphicClipId); graphicsEditor.close(); tryCompare(graphicsEditor, "visible", false)
        dialog = preview(manager)
        control(dialog.footer, "startSequencePreview").clicked()
        tryCompare(sequencePreviewController, "busy", false, 30000)
        compare(sequencePreviewController.status, "completed", sequencePreviewController.message)
        findings = sequencePreviewController.report.videoFrameAnalysis.findings
        index = findings.findIndex(function(item) { return item.rule === "subtitle_graphic_overlap_risk" })
        verify(index >= 0)
        control(dialog.contentItem, "editSequenceVideoFinding_" + index + "_" + bindingId).clicked()
        tryCompare(dialog, "visible", false)
        var styleEditor = findChild(appWindow, "sequenceSubtitleStyleDialog"); tryCompare(styleEditor, "opened", true)
        compare(styleEditor.bindingId, bindingId)
    }
    function test_previewAudioProcessorBypassIsTemporary() {
        if (!sequencePlaybackAvailable) skip("本机未配置实际序列播放工作进程")
        var manager = openManager(); create(manager); add(manager)
        control(manager.contentItem, "openAudioAutomation").clicked()
        var editor = findChild(appWindow, "sequenceAudioAutomationDialog"); tryCompare(editor, "opened", true)
        editor.addEffect("limiter"); editor.preview(); verify(editor.impact.canApply, editor.localError)
        var confirmation = control(editor.contentItem, "confirmAudioAutomation")
        confirmation.checked = true; confirmation.toggled()
        control(editor.contentItem, "applyAudioAutomation").clicked(); compare(editor.localError, "")
        manager.refresh(manager.sequence.versionId)
        var saved = JSON.stringify(manager.sequence.audioTracks[0].effects)
        compare(manager.sequence.audioTracks[0].effects.length, 1)
        var dialog = preview(manager)
        var bypass = control(dialog.contentItem, "sequencePreviewBypassAudioProcessors")
        verify(bypass.visible); verify(!bypass.checked)
        control(dialog.footer, "startSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 30000)
        compare(sequencePreviewController.status, "completed", sequencePreviewController.message)
        verify(!sequencePreviewController.report.audioEffectsBypassed)
        verify(control(dialog.contentItem, "sequenceAudioProcessorPreviewMode").text.indexOf("已保存") >= 0)
        bypass.checked = true; bypass.toggled()
        control(dialog.footer, "startSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 30000)
        compare(sequencePreviewController.status, "completed", sequencePreviewController.message)
        verify(sequencePreviewController.report.audioEffectsBypassed)
        verify(control(dialog.contentItem, "sequenceAudioProcessorPreviewMode").text.indexOf("旁路") >= 0)
        compare(JSON.stringify(manager.sequence.audioTracks[0].effects), saved)
        compare(JSON.stringify(projectController.editSequenceSnapshot(manager.sequence.versionId).sequence.audioTracks[0].effects), saved)
    }
    function test_audioFindingReportsItsClipAndJumpsBackToEdit() {
        if (!sequencePlaybackAvailable) skip("本机未配置实际序列播放工作进程")
        var manager = openManager(); create(manager); add(manager); var clipId = manager.sequence.audioTracks[0].clips[0].id
        var dialog = preview(manager)
        control(dialog.footer, "startSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 30000)
        compare(sequencePreviewController.status, "completed", sequencePreviewController.message)
        var finding = sequencePreviewController.report.audioSignalAnalysis.findings[0]
        verify(/^[0-9a-f]{64}$/.test(finding.id))
        verify(finding.editTargets.some(function(target) { return target.clipId === clipId && target.mediaType === "audio" }))
        var confirm = control(dialog.contentItem, "confirmSequenceAudioFinding_0")
        verify(confirm !== null)
        confirm.clicked()
        var confirmation = findChild(dialog, "sequenceFindingConfirmationDialog"); tryCompare(confirmation, "opened", true)
        var reason = control(confirmation.contentItem, "sequenceFindingConfirmationReason")
        reason.text = "试听确认，此处静音属于片段内容。"
        control(confirmation.footer, "saveSequenceFindingConfirmation").clicked()
        compare(sequencePreviewController.report.audioSignalAnalysis.findings[0].reviewStatus, "intentional")
        compare(sequencePreviewController.report.audioSignalAnalysis.findings[0].reviewReason, "试听确认，此处静音属于片段内容。")
        control(dialog.contentItem, "ignoreSequenceAudioFinding_0").clicked()
        compare(sequencePreviewController.report.audioSignalAnalysis.findings[0].reviewStatus, "ignored")
        control(dialog.contentItem, "closeSequenceAudioFinding_0").clicked()
        compare(sequencePreviewController.report.audioSignalAnalysis.findings[0].reviewStatus, "addressed")
        control(dialog.contentItem, "reopenSequenceAudioFinding_0").clicked()
        compare(sequencePreviewController.report.audioSignalAnalysis.findings[0].reviewStatus, "")
        control(dialog.footer, "startSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 30000)
        compare(sequencePreviewController.status, "completed", sequencePreviewController.message)
        compare(sequencePreviewController.report.audioSignalAnalysis.findings[0].id, finding.id)
        compare(sequencePreviewController.report.audioSignalAnalysis.findings[0].reviewStatus, "")
        compare(sequencePreviewController.report.versionFindings.runs.length, 1)
        compare(sequencePreviewController.report.versionFindings.findings.length, 4)
        verify(sequencePreviewController.report.versionFindings.findings.some(function(item) { return item.rule === "picture_gap" }))
        verify(control(dialog.contentItem, "sequenceVersionReviewWorkspace").visible)
        verify(control(dialog.contentItem, "sequenceVersionReviewWorkspace").children.length > 0)
        var audioAnalysis = sequencePreviewController.report.audioSignalAnalysis
        verify(audioAnalysis.dialogueBalanceMethod.length > 0)
        verify(audioAnalysis.coordinateBasis.length > 0)
        dialog.close(); tryCompare(dialog, "visible", false)
        dialog = preview(manager)
        compare(dialog.versionWorkspace.ready, true)
        compare(dialog.versionWorkspace.runs.length, 1)
        compare(dialog.versionWorkspace.findings.length, 4)
        verify(dialog.versionWorkspace.findings.some(function(item) { return item.rule === "picture_gap" }))
        var savedAudioMethod = dialog.versionWorkspace.runs[0].analysis.audioMethod
        verify(savedAudioMethod.indexOf("ITU-R BS.1770-4") >= 0)
        verify(savedAudioMethod.indexOf("4× cubic inter-sample estimate") >= 0)
        verify(savedAudioMethod.indexOf(audioAnalysis.dialogueBalanceMethod) >= 0)
        verify(savedAudioMethod.indexOf(audioAnalysis.coordinateBasis) >= 0)
        verify(control(dialog.contentItem, "sequenceVersionReviewWorkspace").visible)
        var pictureGapIndex = dialog.versionWorkspace.findings.findIndex(function(item) { return item.rule === "picture_gap" })
        verify(pictureGapIndex >= 0)
        control(dialog.contentItem, "ignoreVersionFinding_" + pictureGapIndex).clicked()
        compare(dialog.versionWorkspace.findings[pictureGapIndex].reviewStatus, "ignored")
        control(dialog.contentItem, "closeVersionFinding_" + pictureGapIndex).clicked()
        compare(dialog.versionWorkspace.findings[pictureGapIndex].reviewStatus, "addressed")
        control(dialog.contentItem, "reopenVersionFinding_" + pictureGapIndex).clicked()
        compare(dialog.versionWorkspace.findings[pictureGapIndex].reviewStatus, "")
        control(dialog.footer, "startSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 30000)
        compare(sequencePreviewController.status, "completed", sequencePreviewController.message)
        control(dialog.contentItem, "editSequenceAudioFinding_0_" + clipId).clicked()
        tryCompare(dialog, "visible", false)
        var editor = findChild(appWindow, "sequenceClipDialog"); tryCompare(editor, "opened", true)
        compare(editor.mediaType, "audio"); compare(editor.clipData.id, clipId)
    }
    function test_confirmedSyncDriftAppearsInWorkspaceAndJumpsToAudioClip() {
        if (!sequencePlaybackAvailable || !sequenceProbeAvailable) skip("本机未配置实际序列媒体工作进程")
        var manager = openManager(); create(manager); add(manager)
        var audioTrack = manager.sequence.audioTracks[0]
        var audioClipId = audioTrack.clips[0].id
        verify(projectController.importShotMediaAsset(projectController.shots[0].id, "video", localRec709VideoFixture, "picture"), projectController.errorMessage)
        manager.refresh()
        var choices = sequenceSourceController.choices(manager.baseline, "video")
        compare(choices.length, 1)
        var videoTrack = manager.sequence.videoTracks[0]
        verify(sequenceSourceController.add(manager.baseline, videoTrack.id, choices[0].key, 0, 0))
        tryCompare(sequenceSourceController, "busy", false, 15000)
        compare(sequenceSourceController.status, "completed", sequenceSourceController.message)
        manager.refresh()
        var videoClipId = manager.sequence.videoTracks[0].clips[0].id

        var createSync = {operation:"create", groupId:"", name:"已确认视听同步", referenceId:videoClipId,
            memberIds:[videoClipId, audioClipId]}
        var syncPreview = projectController.previewEditSequenceSynchronization(manager.baseline, createSync)
        verify(syncPreview.ready, syncPreview.error)
        verify(projectController.applyEditSequenceSynchronization(manager.baseline, createSync, syncPreview.confirmation), projectController.errorMessage)
        manager.refresh()
        compare(manager.sequence.syncGroups.length, 1)
        var unlinkSync = {operation:"unlink", groupId:manager.sequence.syncGroups[0].id, name:"", referenceId:"", memberIds:[]}
        syncPreview = projectController.previewEditSequenceSynchronization(manager.baseline, unlinkSync)
        verify(syncPreview.ready, syncPreview.error)
        verify(projectController.applyEditSequenceSynchronization(manager.baseline, unlinkSync, syncPreview.confirmation), projectController.errorMessage)
        manager.refresh()
        var move = projectController.previewEditSequenceMove(manager.baseline, [audioClipId], "1")
        verify(move.ready, move.error)
        verify(projectController.applyEditSequenceMove(manager.baseline, [audioClipId], "1", move.confirmation), projectController.errorMessage)
        manager.refresh()
        compare(manager.sequence.audioTracks[0].clips[0].startSample, 1920)

        var dialog = preview(manager)
        control(dialog.footer, "startSequencePreview").clicked()
        tryCompare(sequencePreviewController, "busy", false, 60000)
        compare(sequencePreviewController.status, "completed", sequencePreviewController.message)
        var audioFindings = sequencePreviewController.report.audioSignalAnalysis.findings
        var findingIndex = audioFindings.findIndex(function(item) { return item.rule === "sync_reference_drift" })
        verify(findingIndex >= 0)
        var finding = audioFindings[findingIndex]
        compare(finding.sequenceFrame, 1)
        compare(finding.driftNumerator, 1); compare(finding.driftDenominator, 25)
        verify(finding.editTargets.some(function(target) { return target.clipId === audioClipId
            && target.trackId === audioTrack.id && target.mediaType === "audio" }))
        verify(sequencePreviewController.report.versionFindings.findings.some(function(item) {
            return item.rule === "sync_reference_drift" && item.category === "audio"
                && item.editTargets.some(function(target) { return target.clipId === audioClipId })
        }))
        verify(control(dialog.contentItem, "sequenceVersionReviewWorkspace").visible)
        dialog.close(); tryCompare(dialog, "visible", false)
        dialog = preview(manager)
        compare(dialog.versionWorkspace.ready, true)
        verify(dialog.versionWorkspace.findings.some(function(item) {
            return item.rule === "sync_reference_drift" && item.category === "audio"
                && item.editTargets.some(function(target) { return target.clipId === audioClipId })
        }))
        control(dialog.footer, "startSequencePreview").clicked()
        tryCompare(sequencePreviewController, "busy", false, 60000)
        compare(sequencePreviewController.status, "completed", sequencePreviewController.message)
        control(dialog.contentItem, "editSequenceAudioFinding_" + findingIndex + "_" + audioClipId).clicked()
        tryCompare(dialog, "visible", false)
        var editor = findChild(appWindow, "sequenceClipDialog"); tryCompare(editor, "opened", true)
        compare(editor.mediaType, "audio"); compare(editor.clipData.id, audioClipId)
    }
    function test_previewCloseCancelsPreparation() {
        if (!sequencePlaybackAvailable) skip("本机未配置实际序列播放工作进程")
        var manager = openManager(); create(manager); add(manager); var dialog = preview(manager)
        control(dialog.footer, "startSequencePreview").clicked(); verify(sequencePreviewController.busy)
        appWindow.close(); verify(appWindow.visible)
        tryCompare(sequencePreviewController, "busy", false, 30000); compare(sequencePreviewController.status, "cancelled")
        verify(!sequencePreviewController.report.playbackCompleted); compare(manager.sequence.audioTracks[0].clips.length, 1)
    }
    function test_customCanvasKeepsDisplayAspect() {
        if (!sequencePlaybackAvailable) skip("本机未配置实际序列播放工作进程")
        var manager = openManager(); create(manager); add(manager)
        verify(projectController.changeEditSequenceFormat(manager.baseline,
            {width: 1921, height: 1080, channels: 2, rateNumerator: 25, rateDenominator: 1}, true))
        manager.refresh()
        var dialog = preview(manager)
        verify(dialog.previewPlan.ready, dialog.previewPlan.error)
        compare(dialog.previewPlan.width, 640); compare(dialog.previewPlan.height, 360)
        control(dialog.footer, "startSequencePreview").clicked()
        tryCompare(sequencePreviewController, "busy", false, 30000)
        compare(sequencePreviewController.status, "completed", sequencePreviewController.message)
        var picture = control(dialog.contentItem, "sequencePreviewImage")
        verify(sequencePreviewController.frameAvailable)
        tryCompare(picture, "status", Image.Ready)
        verify(picture.visible); verify(picture.width > 0 && picture.height > 0)
        verify(Math.abs(picture.width / picture.height - 1921 / 1080) < 0.000001)
        compare(manager.sequence.width, 1921); compare(manager.sequence.height, 1080)
    }
    function test_previewCacheReuseBypassAndClear() {
        if (!sequencePlaybackAvailable) skip("本机未配置实际序列播放工作进程")
        var manager = openManager(); create(manager); add(manager); var dialog = preview(manager)
        var reuse = control(dialog.contentItem, "sequencePreviewReuseCache")
        verify(!reuse.checked); verify(accessibilityTestProbe.accessibleState(reuse).name.length > 0)
        reuse.checked = true; reuse.toggled()
        control(dialog.footer, "startSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 30000)
        compare(sequencePreviewController.status, "completed", sequencePreviewController.message)
        compare(sequencePreviewController.report.pictureCache.stored, 1)
        control(dialog.footer, "startSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 30000)
        compare(sequencePreviewController.status, "completed", sequencePreviewController.message)
        compare(sequencePreviewController.report.pictureCache.hit, 1)
        reuse.checked = false; reuse.toggled()
        control(dialog.footer, "startSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 30000)
        compare(sequencePreviewController.status, "completed", sequencePreviewController.message)
        compare(sequencePreviewController.report.pictureCache.disabled, 1)
        control(dialog.contentItem, "clearSequencePreviewCache").clicked()
        var confirm = findChild(appWindow, "clearSequenceCacheConfirmation"); tryCompare(confirm, "opened", true)
        keyClick(Qt.Key_Escape); tryCompare(confirm, "visible", false)
        reuse.checked = true; reuse.toggled()
        control(dialog.footer, "startSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 30000)
        compare(sequencePreviewController.status, "completed", sequencePreviewController.message)
        compare(sequencePreviewController.report.pictureCache.hit, 1)
        control(dialog.contentItem, "clearSequencePreviewCache").clicked(); tryCompare(confirm, "opened", true)
        var clear = control(confirm.footer, "confirmClearSequenceCache"); clear.forceActiveFocus(); keyClick(Qt.Key_Space)
        tryCompare(confirm, "visible", false); verify(sequencePreviewController.message.indexOf("已清理") >= 0)
        control(dialog.footer, "startSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 30000)
        compare(sequencePreviewController.status, "completed", sequencePreviewController.message)
        compare(sequencePreviewController.report.pictureCache.stored, 1)
        verify(sequencePreviewController.clearCache())
    }
    function test_soundDuckingSettingAndPreviewContext() {
        if (!sequencePlaybackAvailable) skip("本机未配置实际序列播放工作进程")
        var manager = openManager(); create(manager)
        verify(projectController.saveSoundCue(projectController.soundCueSnapshot(""), {title:"背景声", category:"music", duckForDialogue:true}))
        var cue = projectController.soundCues[0].id
        verify(soundAudioController.importRecording(cue, localWaveFixture, "背景声", "原创静音样例", "authorized", "自有样例"))
        tryCompare(soundAudioController, "busy", false, 10000); compare(soundAudioController.status, "completed", soundAudioController.message)
        var candidate = projectController.soundCueSnapshot(cue).candidates[0].id
        verify(projectController.editSoundCandidate(projectController.soundCueSnapshot(cue), candidate, {status:"accepted"}))
        manager.refresh()
        verify(sequenceSourceController.add(manager.baseline, manager.sequence.audioTracks[0].id, "sound:" + cue + ":" + candidate, 0, 0))
        tryCompare(sequenceSourceController, "busy", false, 15000); compare(sequenceSourceController.status, "completed", sequenceSourceController.message)
        var dialog = preview(manager); compare(dialog.previewPlan.duckedClips, 1)
        control(dialog.footer, "startSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 30000)
        compare(sequencePreviewController.status, "completed", sequencePreviewController.message); compare(sequencePreviewController.report.duckedClips, 1)
        verify(control(dialog.contentItem, "sequenceDialogueDuckingExplanation").text.indexOf("实际对白电平") >= 0)
        verify(projectController.saveSoundCue(projectController.soundCueSnapshot(cue), {duckForDialogue:false}))
        verify(dialog.stale); compare(sequencePreviewController.status, "idle")
        compare(Object.keys(sequencePreviewController.report).length, 0); verify(!sequencePreviewController.frameAvailable)
        verify(!control(dialog.footer, "startSequencePreview").enabled)
        dialog.close(); tryCompare(dialog, "visible", false)
        manager.refresh(); dialog = preview(manager); compare(dialog.previewPlan.duckedClips, 0)
    }
    function test_subtitleMappingPlaybackAndInvalidation() {
        if (!sequencePlaybackAvailable) skip("本机未配置实际序列播放工作进程")
        var manager = openManager(); create(manager)
        verify(projectController.saveDialogueLine(projectController.newDialogueSnapshot("", "", ""),
            {text:"<跨镜头字幕>", language:"中文", speakerKind:"narration", characterId:"", delivery:{}}, false))
        var line = projectController.dialogueLines[0].id
        verify(dialogueAudioController.importRecording(line, localWaveFixture, "配音", "原创静音样例", "authorized", "自有样例"))
        tryCompare(dialogueAudioController, "busy", false, 10000); compare(dialogueAudioController.status, "completed", dialogueAudioController.message)
        var candidate = projectController.dialogueAudioSnapshot(line).candidates[0].id
        verify(projectController.editDialogueAudio(projectController.dialogueAudioSnapshot(line), candidate, {status:"accepted"}))
        verify(projectController.createSubtitleFromDialogue(projectController.dialogueAudioSnapshot(line)))
        manager.refresh()
        verify(sequenceSourceController.add(manager.baseline, manager.sequence.audioTracks[0].id, "dialogue:" + line + ":" + candidate, 0, 0))
        tryCompare(sequenceSourceController, "busy", false, 15000); compare(sequenceSourceController.status, "completed", sequenceSourceController.message)
        control(manager.contentItem, "openSequenceSubtitles").clicked()
        var editor = findChild(appWindow, "sequenceSubtitleDialog"); tryCompare(editor, "opened", true)
        compare(control(editor.contentItem, "sequenceSubtitleTrack").count, 1)
        var sourceIn = control(editor.contentItem, "sequenceSubtitleIn")
        sourceIn.text = "0.5"; control(editor.footer, "saveSequenceSubtitleBinding").clicked(); verify(editor.visible && editor.localError.length > 0)
        sourceIn.text = "0"
        for (var name of ["sequenceSubtitleTrack", "sequenceSubtitleIn", "sequenceSubtitleOut", "sequenceSubtitleStart"]) {
            var input = control(editor.contentItem, name); verify(accessibilityTestProbe.accessibleState(input).name.length > 0)
            input.forceActiveFocus(); tryCompare(input, "activeFocus", true)
        }
        control(editor.footer, "saveSequenceSubtitleBinding").clicked(); tryCompare(editor, "visible", false)
        compare(manager.sequence.subtitleBindings.length, 1)
        var dialog = preview(manager); compare(dialog.previewPlan.subtitles.segments.length, 1)
        verify(dialog.previewPlan.subtitles.segments[0].audioIncluded)
        control(dialog.footer, "startSequencePreview").clicked()
        tryCompare(sequencePreviewController, "status", "playing", 30000)
        tryVerify(function() { return sequencePreviewController.activeSubtitles.length > 0 }, 30000)
        compare(sequencePreviewController.activeSubtitles[0].text, "<跨镜头字幕>")
        sequencePreviewController.pause(true); compare(sequencePreviewController.status, "paused")
        var overlay = control(dialog.contentItem, "sequenceActiveSubtitles")
        tryVerify(function() { return overlay.visible && overlay.height > 0 })
        var caption = null
        for (var child of overlay.children) for (var node of (child.children || []))
            if (node.text === "<跨镜头字幕>") caption = node
        verify(caption !== null && caption.visible); compare(caption.textFormat, Text.PlainText)
        waitForRendering(appWindow.contentItem)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".sequence-subtitles.png").saved)
        sequencePreviewController.pause(false)
        tryCompare(sequencePreviewController, "busy", false, 30000); compare(sequencePreviewController.status, "completed", sequencePreviewController.message)
        compare(sequencePreviewController.activeSubtitles.length, 0); dialog.close(); tryCompare(dialog, "visible", false)
        var audio = manager.sequence.audioTracks[0].clips[0]
        verify(projectController.changeEditSequenceClip(manager.baseline, audio.id, {start:4800}), projectController.errorMessage); manager.refresh()
        dialog = preview(manager); compare(dialog.previewPlan.subtitles.staleBindings, 1); compare(dialog.previewPlan.subtitles.segments.length, 0)
        dialog.close(); tryCompare(dialog, "visible", false)
        control(manager.contentItem, "openSequenceSubtitles").clicked(); tryCompare(editor, "opened", true)
        var binding = control(editor.contentItem, "sequenceSubtitleBinding"); binding.currentIndex = 1; binding.activated(1)
        control(editor.contentItem, "sequenceSubtitleStart").text = "4800"
        control(editor.footer, "saveSequenceSubtitleBinding").clicked(); tryCompare(editor, "visible", false)
        compare(projectController.editSequenceSubtitleInfo(manager.baseline).selection.staleBindings, 0)
        control(manager.contentItem, "openSequenceSubtitles").clicked(); tryCompare(editor, "opened", true)
        binding.currentIndex = 1; binding.activated(1)
        control(editor.footer, "removeSequenceSubtitleBinding").clicked()
        var confirmation = findChild(appWindow, "removeSequenceSubtitleConfirmation"); tryCompare(confirmation, "opened", true)
        keyClick(Qt.Key_Escape); tryCompare(confirmation, "visible", false); compare(manager.sequence.subtitleBindings.length, 1)
        control(editor.footer, "removeSequenceSubtitleBinding").clicked(); tryCompare(confirmation, "opened", true)
        control(confirmation.footer, "confirmRemoveSequenceSubtitle").clicked(); tryCompare(editor, "visible", false)
        compare(manager.sequence.subtitleBindings.length, 0); compare(projectController.subtitleTracks.length, 1)
        compare(projectController.dialogueAudioSnapshot(line).candidates[0].status, "accepted")
    }
}
