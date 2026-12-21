import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp
import "../../qml/Forge" as Forge

TestCase {
    name: "DialogueMediaBatchWorkflow"
    when: windowShown
    property var appWindow: null
    property string lineId: ""
    property string candidateId: ""
    Component { id: mainComponent; SceneForgeApp.Main { visible: true; width: 1100; height: 900 } }
    function control(item, name) {
        var found = findChild(item, name)
        if (found) return found
        if (item.objectName === name) return item
        for (var child of (item.children || [])) { found = control(child, name); if (found) return found }
        return null
    }
    function init() {
        failOnWarning(/file:.*Dialogue.*Dialog.qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/media-batch-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("整集媒体检查", "", "series"))
        verify(projectController.createScene()); verify(projectController.createShot(projectController.scenes[0].id))
        var shot = projectController.shots[0].id
        verify(projectController.importShotMediaAsset(shot, "video", localVideoTimingFixture, "video_reference"))
        verify(projectController.importShotMediaAsset(shot, "subtitle", localSubtitleTimingFixture, "subtitle_reference"))
        verify(projectController.saveDialogueLine(projectController.newDialogueSnapshot("", "", ""),
            { text: "天亮后见。", language: "中文", speakerKind: "narration", characterId: "", delivery: {} }, false))
        lineId = projectController.dialogueLines[0].id
        verify(dialogueAudioController.importRecording(lineId, localWaveFixture, "本人录音", "原创静音样例", "unknown", ""))
        tryCompare(dialogueAudioController, "busy", false, 10000)
        compare(dialogueAudioController.status, "completed", dialogueAudioController.message)
        candidateId = projectController.dialogueAudioSnapshot(lineId).candidates[0].id
        verify(projectController.editDialogueAudio(projectController.dialogueAudioSnapshot(lineId), candidateId, { shotId: shot, status: "accepted" }))
        var video = projectController.mediaAssets.find(x => x.mediaType === "video").id
        var subtitle = projectController.mediaAssets.find(x => x.mediaType === "subtitle").id
        verify(dialogueMediaCheckController.start(lineId, candidateId, video, subtitle, true))
        tryCompare(dialogueMediaCheckController, "busy", false, 10000)
        verify(dialogueMediaCheckController.compareSubtitle(1, true)); verify(dialogueMediaCheckController.saveSelection(true))
        tryCompare(dialogueMediaCheckController, "busy", false, 10000)
        compare(projectController.dialogueMediaLinkStatus(lineId, candidateId).status, "linked", dialogueMediaCheckController.message)
        verify(projectController.saveDialogueLine(projectController.newDialogueSnapshot("", "", lineId),
            { text: "See you at dawn.", language: "English", speakerKind: "narration", characterId: "", delivery: {} }, false))
        appWindow = mainComponent.createObject(null); verify(appWindow !== null)
        appWindow.requestActivate(); tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        dialogueMediaBatchController.cancel(); tryCompare(dialogueMediaBatchController, "busy", false, 10000)
        dialogueMediaBatchController.reset(); dialogueMediaCheckController.reset()
        if (appWindow) appWindow.destroy()
        appWindow = null
        projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }
    function openBatch() {
        control(appWindow.contentItem, "openDialogueManager").clicked()
        var manager = findChild(appWindow, "dialogueManagerDialog"); tryCompare(manager, "opened", true)
        control(manager.contentItem, "checkDialogueAudio").clicked()
        var review = findChild(appWindow, "dialogueAudioReviewDialog"); tryCompare(review, "opened", true)
        control(review.contentItem, "openDialogueMediaBatch").clicked()
        var dialog = findChild(appWindow, "dialogueMediaBatchDialog"); tryCompare(dialog, "opened", true)
        return dialog
    }
    function prepare(dialog) { control(dialog.contentItem, "prepareMediaBatch").clicked() }
    function start(dialog) { control(dialog.contentItem, "startMediaBatch").clicked() }
    function test_explicitScopeLanguageAndActualResults() {
        var dialog = openBatch()
        verify(!control(dialog.contentItem, "startMediaBatch").enabled)
        prepare(dialog); compare(dialogueMediaBatchController.summary.lineCount, 1)
        verify(control(dialog.contentItem, "mediaBatchFiles").text.indexOf("timing-fixture.mp4") >= 0)
        start(dialog); tryCompare(dialogueMediaBatchController, "busy", false, 10000)
        compare(dialogueMediaBatchController.summary.checkedCount, 1, dialogueMediaBatchController.message)
        verify(dialogueMediaBatchController.summary.finalVerificationComplete)
        compare(dialogueMediaBatchController.rows[0].report.frameCount, 25)
        compare(dialogueMediaBatchController.rows[0].comparison.cue.index, 1)
        verify(control(dialog.contentItem, "mediaBatchTiming").text.indexOf("25") >= 0)
        waitForRendering(appWindow.contentItem)
        grabImage(appWindow.contentItem).save(documentImportScreenshotPath + ".dialogue-media-batch.png")
        var language = control(dialog.contentItem, "mediaBatchLanguage")
        language.currentIndex = 1; language.activated(1)
        compare(dialogueMediaBatchController.rows.length, 0)
        prepare(dialog); compare(dialogueMediaBatchController.rows[0].state, "missing_audio")
        verify(!control(dialog.contentItem, "startMediaBatch").enabled)
    }
    function test_cancelCloseExitAndEpisode() {
        var dialog = openBatch(); prepare(dialog); start(dialog)
        control(dialog.contentItem, "cancelMediaBatch").clicked()
        tryCompare(dialogueMediaBatchController, "busy", false, 10000)
        verify(dialogueMediaBatchController.summary.cancelled)
        verify(!dialogueMediaBatchController.summary.finalVerificationComplete)
        compare(dialogueMediaBatchController.rows.length, 1)
        prepare(dialog); start(dialog); keyClick(Qt.Key_Escape)
        tryCompare(dialog, "opened", false); tryCompare(dialogueMediaBatchController, "busy", false, 10000)
        compare(dialogueMediaBatchController.rows.length, 0)
        dialog.showBatch("中文"); tryCompare(dialog, "opened", true); prepare(dialog); start(dialog)
        appWindow.close(); verify(appWindow.visible)
        tryCompare(dialogueMediaBatchController, "busy", false, 10000)
        verify(!projectController.audioIoBusy)
        verify(projectController.createEpisode("下一集")); tryCompare(dialog, "opened", false)
        compare(dialogueMediaBatchController.rows.length, 0)
    }
    function test_signalModeIncludesUnlinkedRecording() {
        verify(projectController.saveDialogueLine(projectController.newDialogueSnapshot("", "", ""),
            {text:"尚未关联画面的对白。", language:"中文", speakerKind:"narration", characterId:"", delivery:{}},false))
        var unlinked=projectController.dialogueLines[projectController.dialogueLines.length-1].id
        verify(dialogueAudioController.importRecording(unlinked,localWaveFixture,"独立录音","原创静音","unknown",""))
        tryCompare(dialogueAudioController,"busy",false,10000); compare(dialogueAudioController.status,"completed")
        var audioId=projectController.dialogueAudioSnapshot(unlinked).candidates[0].id
        verify(projectController.editDialogueAudio(projectController.dialogueAudioSnapshot(unlinked),audioId,{status:"accepted"}))
        var dialog=openBatch(), mode=control(dialog.contentItem,"mediaBatchMode")
        prepare(dialog); compare(dialogueMediaBatchController.summary.readyCount,1)
        mode.currentIndex=1; mode.activated(1)
        compare(dialogueMediaBatchController.rows.length,0)
        prepare(dialog); compare(dialogueMediaBatchController.summary.readyCount,2)
        start(dialog); tryCompare(dialogueMediaBatchController,"busy",false,10000)
        compare(dialogueMediaBatchController.summary.checkedCount,2)
        verify(dialogueMediaBatchController.summary.finalVerificationComplete)
        var list=control(dialog.contentItem,"mediaBatchRows")
        list.currentIndex=dialogueMediaBatchController.rows.findIndex(x=>x.lineId===unlinked)
        verify(control(dialog.contentItem,"mediaBatchFiles").text.indexOf("本模式不读取")>=0)
        verify(control(dialog.contentItem,"mediaBatchSignal").text.indexOf("无信号")>=0)
        compare(dialogueMediaBatchController.rows[list.currentIndex].signalReport.frameCount,12800)
        compare(dialogueMediaBatchController.rows[list.currentIndex].report,undefined)
        for(var name of ["mediaBatchMode","mediaBatchSignal"]) {
            var state=accessibilityTestProbe.accessibleState(control(dialog.contentItem,name))
            verify(state.name.length>0&&state.focusable,name)
        }
        waitForRendering(appWindow.contentItem)
        var capture=accessibilityTestProbe.captureWindow(appWindow,documentImportScreenshotPath+".audio-signal-batch.png")
        verify(capture.saved); compare(capture.width,Math.round(appWindow.width*capture.ratio))
        mode.currentIndex=0; mode.activated(0)
        compare(dialogueMediaBatchController.rows.length,0); verify(!control(dialog.contentItem,"startMediaBatch").enabled)
    }
    function test_changedPlanAndInspectLine() {
        var dialog = openBatch(); prepare(dialog)
        verify(projectController.editDialogueAudio(projectController.dialogueAudioSnapshot(lineId), candidateId, { placementSeconds: 0.1 }))
        compare(dialogueMediaBatchController.rows.length, 0)
        verify(!control(dialog.contentItem, "startMediaBatch").enabled)
        prepare(dialog); compare(dialogueMediaBatchController.rows[0].state, "needs_review")
        control(dialog.contentItem, "inspectMediaBatchLine").clicked()
        tryCompare(dialog, "opened", false)
        var audio = findChild(appWindow, "dialogueAudioDialog"); tryCompare(audio, "opened", true)
        compare(audio.lineId, lineId)
    }
    function test_keyboardSmallWindowAndAccessibleNames() {
        var dialog = openBatch(); prepare(dialog)
        for (var name of ["mediaBatchMode", "mediaBatchLanguage", "prepareMediaBatch", "startMediaBatch", "mediaBatchRows", "mediaBatchDetails", "inspectMediaBatchLine", "closeMediaBatch"]) {
            var state = accessibilityTestProbe.accessibleState(control(dialog.contentItem, name))
            verify(state.name.length > 0 && state.focusable, name)
        }
        appWindow.width = 680; appWindow.height = 560; wait(120)
        for (var target of ["mediaBatchLanguage", "mediaBatchRows", "mediaBatchDetails", "closeMediaBatch"]) {
            var item = control(dialog.contentItem, target); item.forceActiveFocus(Qt.TabFocusReason)
            tryCompare(item, "activeFocus", true); wait(40)
            var point = item.mapToItem(dialog.contentItem, 0, 0)
            verify(point.y >= 0 && point.y + item.height <= dialog.contentItem.height + 1, target + " is clipped")
        }
        var list = control(dialog.contentItem, "mediaBatchRows"); list.forceActiveFocus()
        keyClick(Qt.Key_Down); compare(list.currentIndex, 0)
        keyClick(Qt.Key_Tab); verify(!list.activeFocus)
    }
    function test_multipleRowsSelectionAndProgress() {
        verify(projectController.saveDialogueLine(projectController.newDialogueSnapshot("", "", ""),
            { text: "第二句尚未录音。", language: "中文", speakerKind: "narration", characterId: "", delivery: {} }, false))
        var dialog = openBatch(); prepare(dialog)
        var list = control(dialog.contentItem, "mediaBatchRows")
        compare(list.count, 2); list.forceActiveFocus(); keyClick(Qt.Key_Down)
        compare(list.currentIndex, 1); compare(dialog.selected.text, "第二句尚未录音。")
        start(dialog); tryCompare(dialogueMediaBatchController, "busy", false, 10000)
        compare(list.currentIndex, 1, "进度更新改变所选句子")
        compare(dialog.selected.text, "第二句尚未录音。")
        compare(dialogueMediaBatchController.summary.checkedCount, 1)
        compare(dialogueMediaBatchController.summary.unavailableCount, 1)
        var background = control(list.contentItem, "mediaBatchRowBackground_1")
        verify(background !== null)
        compare(background.color, Forge.Theme.selected)
        compare(background.border.color, Forge.Theme.accent)
        verify(!Qt.colorEqual(background.color, control(list.contentItem, "mediaBatchRowBackground_0").color))
    }
    function formalMode(dialog) {
        var mode = control(dialog.contentItem, "mediaBatchMode")
        mode.currentIndex = 2; mode.activated(2); prepare(dialog)
    }
    function chooseFormalVideo(dialog) {
        var video = control(dialog.contentItem, "mediaBatchSubtitleVideo")
        verify(video.visible && video.enabled)
        compare(video.currentIndex, 0)
        var state = accessibilityTestProbe.accessibleState(video)
        verify(state.name.length > 0 && state.focusable && !state.disabled)
        video.forceActiveFocus(Qt.TabFocusReason); keyClick(Qt.Key_Down)
        compare(video.currentIndex, 1)
    }
    function test_formalSubtitleScopeAndResults() {
        verify(projectController.createSubtitleFromDialogue(projectController.dialogueAudioSnapshot(lineId)))
        var before = JSON.stringify(projectController.subtitleTracks)
        var link = JSON.stringify(projectController.dialogueMediaLinkStatus(lineId, candidateId))
        var dialog = openBatch(); formalMode(dialog)
        compare(dialogueMediaBatchController.summary.formalSubtitles, true)
        compare(dialogueMediaBatchController.summary.itemCount, 1)
        compare(dialogueMediaBatchController.rows[0].state, "missing_video")
        verify(!control(dialog.contentItem, "startMediaBatch").enabled)
        chooseFormalVideo(dialog)
        compare(dialogueMediaBatchController.summary.readyCount, 1)
        start(dialog); tryCompare(dialogueMediaBatchController, "busy", false, 10000)
        compare(dialogueMediaBatchController.summary.checkedCount, 1, dialogueMediaBatchController.message)
        verify(dialogueMediaBatchController.summary.finalVerificationComplete)
        var row = dialogueMediaBatchController.rows[0]
        compare(row.report.frameCount, 25)
        compare(row.report.formalSubtitle.trackId, projectController.subtitleTracks[0].id)
        compare(row.comparison.cue.id, projectController.subtitleTracks[0].segments[0].id)
        verify(row.findings.some(x => x.rule === "subtitle_review"))
        verify(!row.findings.some(x => x.rule === "subtitle_unlinked" || x.rule === "subtitle_overlap"))
        compare(JSON.stringify(projectController.subtitleTracks), before)
        compare(JSON.stringify(projectController.dialogueMediaLinkStatus(lineId, candidateId)), link)
        verify(control(dialog.contentItem, "mediaBatchSubtitleComparison").text.indexOf("正式字幕当前修订") >= 0)
        waitForRendering(appWindow.contentItem)
        var capture = accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".formal-subtitle-batch.png")
        verify(capture.saved); compare(capture.width, Math.round(appWindow.width * capture.ratio))
        var language = control(dialog.contentItem, "mediaBatchLanguage")
        language.currentIndex = 1; language.activated(1); prepare(dialog)
        compare(dialogueMediaBatchController.rows.length, 1)
        compare(dialogueMediaBatchController.rows[0].state, "missing_audio")
        verify(!control(dialog.contentItem, "startMediaBatch").enabled)
    }
    function test_formalRowsKeepStableSegmentSelection() {
        verify(projectController.createSubtitleFromDialogue(projectController.dialogueAudioSnapshot(lineId)))
        verify(dialogueAudioController.importRecording(lineId, localWaveFixture, "新候选", "原创静音", "unknown", ""))
        tryCompare(dialogueAudioController, "busy", false, 10000)
        var candidates = projectController.dialogueAudioSnapshot(lineId).candidates
        var next = candidates[candidates.length - 1].id
        verify(projectController.editDialogueAudio(projectController.dialogueAudioSnapshot(lineId), next, {shotId: projectController.shots[0].id, status: "accepted"}))
        verify(projectController.createSubtitleFromDialogue(projectController.dialogueAudioSnapshot(lineId)))
        var dialog = openBatch(); formalMode(dialog)
        compare(dialogueMediaBatchController.rows.length, 2)
        compare(dialogueMediaBatchController.summary.lineCount, 1)
        var list = control(dialog.contentItem, "mediaBatchRows")
        list.forceActiveFocus(); keyClick(Qt.Key_Down); compare(list.currentIndex, 1)
        var identity = String(dialog.selected.rowId)
        chooseFormalVideo(dialog); compare(dialog.selected.rowId, identity)
        appWindow.width = 680; appWindow.height = 560
        var video = control(dialog.contentItem, "mediaBatchSubtitleVideo")
        video.forceActiveFocus(Qt.TabFocusReason); tryCompare(video, "activeFocus", true); wait(40)
        var point = video.mapToItem(appWindow.contentItem, 0, 0)
        verify(point.y >= 0 && point.y + video.height <= appWindow.height)
        start(dialog); tryCompare(dialogueMediaBatchController, "busy", false, 10000)
        compare(dialog.selected.rowId, identity); compare(list.currentIndex, 1)
        compare(dialogueMediaBatchController.summary.checkedCount, 1)
        compare(dialogueMediaBatchController.summary.unavailableCount, 1)
        compare(dialogueMediaBatchController.rows[0].state, "input_error")
        prepare(dialog)
        verify(projectController.saveSubtitleSegment(projectController.subtitleTrackSnapshot(projectController.subtitleTracks[0].id), identity,
            {text: "字幕新修订", startMilliseconds: 0, endMilliseconds: 700}, false))
        compare(dialogueMediaBatchController.rows.length, 0)
        verify(!control(dialog.contentItem, "startMediaBatch").enabled)
    }
    function test_formalOrphanSubtitleRemainsListed() {
        verify(projectController.createSubtitleFromDialogue(projectController.dialogueAudioSnapshot(lineId)))
        var dialog = openBatch(); formalMode(dialog)
        var english = projectController.dialogueLines.find(x => x.language === "English").id
        verify(projectController.removeDialogueLine(projectController.dialogueLineSnapshot(english)))
        verify(projectController.removeDialogueLine(projectController.dialogueLineSnapshot(lineId)))
        dialog.close(); tryCompare(dialog, "visible", false)
        dialog.showBatch("中文"); tryCompare(dialog, "opened", true); formalMode(dialog)
        compare(control(dialog.contentItem, "mediaBatchLanguage").currentText, "中文")
        compare(dialogueMediaBatchController.rows.length, 1)
        compare(dialogueMediaBatchController.rows[0].state, "input_error")
        verify(!dialogueMediaBatchController.rows[0].lineAvailable)
        verify(!control(dialog.contentItem, "inspectMediaBatchLine").enabled)
        verify(!control(dialog.contentItem, "startMediaBatch").enabled)
        keyClick(Qt.Key_Escape); tryCompare(dialog, "visible", false)
    }
}
