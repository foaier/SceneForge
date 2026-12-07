import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "DialogueAudioWorkflow"
    when: windowShown
    property var appWindow: null
    property string lineId: ""
    Component { id: mainComponent; SceneForgeApp.Main { visible: true; width: 1100; height: 900 } }
    function control(item, name) {
        var found = findChild(item, name)
        if (found) return found
        if (item.objectName === name) return item
        for (var child of (item.children || [])) { found = control(child, name); if (found) return found }
        return null
    }
    function edit(field, text) { field.remove(0, field.length); field.insert(0, text); field.textEdited() }
    function init() {
        failOnWarning(/file:.*Dialogue.*Dialog.qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/dialogue-audio-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("录音对白", "", "series"))
        verify(projectController.saveDialogueLine(projectController.newDialogueSnapshot("", "", ""),
            { text: "天亮后见。", language: "中文", speakerKind: "narration", characterId: "", delivery: {} }, false))
        lineId = projectController.dialogueLines[0].id
        appWindow = mainComponent.createObject(null)
        verify(appWindow !== null)
        appWindow.requestActivate(); tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        dialogueAudioController.cancel(); tryCompare(dialogueAudioController, "busy", false, 5000)
        if (appWindow) appWindow.destroy()
        appWindow = null
        projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }
    function openAudio() {
        control(appWindow.contentItem, "openDialogueManager").clicked()
        var manager = findChild(appWindow, "dialogueManagerDialog")
        tryCompare(manager, "opened", true)
        control(manager.contentItem, "audioDialogue_" + lineId).clicked()
        var dialog = findChild(appWindow, "dialogueAudioDialog")
        tryCompare(dialog, "opened", true)
        return dialog
    }
    function importRecording(dialog) {
        dialog.recordingFile = localWaveFixture
        edit(control(dialog.contentItem, "recordingTitle"), "测试录音")
        edit(control(dialog.contentItem, "recordingSource"), "本人录音")
        control(dialog.contentItem, "importDialogueRecording").clicked()
        tryCompare(dialogueAudioController, "busy", false, 5000)
        compare(dialogueAudioController.status, "completed", dialogueAudioController.message)
        tryVerify(() => dialog.candidates.length > 0)
    }
    function test_highResolutionFormat_data() {
        return [{ tag: "float32", url: floatWaveFixture, text: "32 位浮点" },
                { tag: "integer24", url: pcm24WaveFixture, text: "24 位整数" },
                { tag: "valid24", url: valid24WaveFixture, text: "有效 24 位" }]
    }
    function test_highResolutionFormat(data) {
        var dialog = openAudio()
        dialog.recordingFile = data.url
        edit(control(dialog.contentItem, "recordingTitle"), "高位深录音")
        edit(control(dialog.contentItem, "recordingSource"), "原创静音样例")
        control(dialog.contentItem, "importDialogueRecording").clicked()
        tryCompare(dialogueAudioController, "busy", false, 10000)
        compare(dialogueAudioController.status, "completed", dialogueAudioController.message)
        tryVerify(() => dialog.candidates.length === 1)
        verify(control(dialog.contentItem, "recordingFormatInfo").text.indexOf(data.text) >= 0)
        control(dialog.contentItem, "previewDialogueAudio").clicked()
        tryCompare(dialogueAudioController, "busy", false, 5000)
        compare(dialogueAudioController.status, "completed", dialogueAudioController.message)
        verify(dialogueAudioController.message.indexOf("16 位") >= 0)
        if (data.tag === "float32") {
            waitForRendering(appWindow.contentItem)
            var capture = accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".high-depth-audio.png")
            verify(capture.saved)
            compare(capture.width, Math.round(appWindow.width * capture.ratio))
            compare(capture.height, Math.round(appWindow.height * capture.ratio))
        }
    }
    function test_importEditRestoreAndRemove() {
        var dialog = openAudio(); importRecording(dialog)
        compare(dialog.selected.status, "candidate")
        edit(control(dialog.contentItem, "audioClipStart"), "0.1")
        edit(control(dialog.contentItem, "audioClipEnd"), "0.6")
        edit(control(dialog.contentItem, "audioPlacement"), "2.125")
        control(dialog.contentItem, "acceptDialogueAudio").clicked()
        compare(dialog.localError, "")
        compare(dialog.selected.status, "accepted")
        compare(dialog.selected.firstFrame, 1600)
        compare(dialog.selected.endFrame, 9600)
        compare(dialog.selected.placementMilliseconds, 2125)
        control(dialog.contentItem, "rejectDialogueAudio").clicked()
        compare(dialog.selected.status, "rejected")
        control(dialog.contentItem, "restoreDialogueAudio").clicked()
        compare(dialog.selected.status, "candidate")
        control(dialog.contentItem, "previewDialogueAudio").clicked()
        tryCompare(dialogueAudioController, "busy", false, 5000)
        compare(dialogueAudioController.status, "completed", dialogueAudioController.message)
        waitForRendering(appWindow.contentItem)
        control(dialog.contentItem, "previewDialogueAudio").forceActiveFocus(Qt.TabFocusReason)
        wait(80)
        grabImage(appWindow.contentItem).save(documentImportScreenshotPath + ".dialogue-audio.png")
        control(dialog.contentItem, "removeDialogueAudio").clicked()
        var removal = findChild(appWindow, "removeDialogueAudioConfirmation")
        tryCompare(removal, "opened", true); removal.accept()
        compare(dialog.candidates.length, 0)
    }
    function test_errorsDoNotLoseDraftAndStaleGuard() {
        var dialog = openAudio()
        control(dialog.contentItem, "importDialogueRecording").clicked()
        compare(dialogueAudioController.status, "failed")
        importRecording(dialog)
        edit(control(dialog.contentItem, "audioCandidateTitle"), "待保留的草稿")
        edit(control(dialog.contentItem, "audioClipStart"), "bad")
        control(dialog.contentItem, "saveDialogueAudio").clicked()
        verify(dialog.localError.length > 0 && dialog.dirty)
        compare(control(dialog.contentItem, "audioCandidateTitle").text, "待保留的草稿")
        edit(control(dialog.contentItem, "audioClipStart"), "0")
        verify(projectController.saveDialogueLine(projectController.dialogueLineSnapshot(lineId),
            { text: "来源在别处改变", language: "中文", speakerKind: "narration", characterId: "", delivery: {} }, false))
        control(dialog.contentItem, "saveDialogueAudio").clicked()
        verify(dialog.localError.indexOf("已变化") >= 0)
        compare(control(dialog.contentItem, "audioCandidateTitle").text, "待保留的草稿")
        control(dialog.contentItem, "refreshDialogueAudio").clicked()
        verify(dialog.selected.stale && !dialog.dirty)
        compare(control(dialog.contentItem, "audioCandidateTitle").text, "测试录音")
    }
    function test_dialogueMixSettings() {
        var dialog = openAudio(); importRecording(dialog)
        var gain = control(dialog.contentItem, "dialogueMixGain")
        var muted = control(dialog.contentItem, "dialogueMixMuted")
        compare(gain.text, "1"); verify(!muted.checked)
        edit(gain, "0.5"); muted.checked = true; muted.toggled()
        control(dialog.contentItem, "acceptDialogueAudio").clicked()
        compare(dialog.localError, "")
        compare(dialog.selected.mixSettings.gain, 0.5); verify(dialog.selected.mixSettings.muted)
        var plan = projectController.soundMixSnapshot("中文", "", "")
        compare(plan.sources.length, 0); verify(!plan.ready)
        verify(plan.issues.some(item => item.detail.indexOf("静音") >= 0))
        edit(gain, "5")
        control(dialog.contentItem, "saveDialogueAudio").clicked()
        verify(dialog.dirty && dialog.localError.length > 0)
        compare(projectController.dialogueAudioSnapshot(lineId).candidates[0].mixSettings.gain, 0.5)
        control(dialog.contentItem, "refreshDialogueAudio").clicked()
        compare(gain.text, "0.5"); verify(muted.checked && !dialog.dirty)
        // 混音静音不妨碍候选原声比较。
        control(dialog.contentItem, "previewDialogueAudio").clicked()
        tryCompare(dialogueAudioController, "busy", false, 5000)
        compare(dialogueAudioController.status, "completed", dialogueAudioController.message)
        appWindow.width = 820; appWindow.height = 640
        for (var item of [gain, muted]) {
            var state = accessibilityTestProbe.accessibleState(item)
            verify(state.focusable && state.name.length > 0)
            item.forceActiveFocus(Qt.TabFocusReason); tryCompare(item, "activeFocus", true); wait(80)
            var scroll = control(dialog.contentItem, "dialogueAudioScroll")
            var point = item.mapToItem(scroll, 0, 0)
            verify(point.y >= -1 && point.y + item.height <= scroll.height + 1, "mix control not visible while focused")
        }
        appWindow.width = 1100; appWindow.height = 900
        gain.forceActiveFocus(Qt.TabFocusReason); wait(80); waitForRendering(appWindow.contentItem)
        var capture = accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".dialogue-mix.png")
        verify(capture.saved)
        edit(gain, "1"); muted.checked = false; muted.toggled()
        control(dialog.contentItem, "saveDialogueAudio").clicked()
        compare(dialog.localError, ""); compare(dialog.selected.mixSettings, undefined)
        plan = projectController.soundMixSnapshot("中文", "", "")
        verify(plan.ready); compare(plan.sources[0].gain, 1)
    }
    function test_compressedRecordingRoundtrip() {
        var dialog = openAudio()
        dialog.recordingFile = localMp3Fixture
        edit(control(dialog.contentItem, "recordingTitle"), "MP3 录音")
        edit(control(dialog.contentItem, "recordingSource"), "原创静音样例")
        control(dialog.contentItem, "importDialogueRecording").clicked()
        tryCompare(dialogueAudioController, "busy", false, 10000)
        compare(dialogueAudioController.status, "completed", dialogueAudioController.message)
        tryVerify(() => dialog.candidates.length === 1)
        compare(dialog.selected.asset.format, "mp3")
        edit(control(dialog.contentItem, "audioClipStart"), "0.1")
        edit(control(dialog.contentItem, "audioClipEnd"), "0.5")
        control(dialog.contentItem, "acceptDialogueAudio").clicked()
        compare(dialog.selected.status, "accepted", dialog.localError)
        control(dialog.contentItem, "previewDialogueAudio").clicked()
        tryCompare(dialogueAudioController, "busy", false, 10000)
        compare(dialogueAudioController.status, "completed", dialogueAudioController.message)
        compare(dialog.selected.firstFrame, 4410)
        dialog.close()
        var path = projectController.currentProjectPath
        verify(projectController.closeProject()); verify(projectController.openProject(path))
        compare(projectController.dialogueAudioSnapshot(lineId).candidates[0].asset.format, "mp3")
    }
    function test_windowCloseCancelsImportBeforeExit() {
        verify(dialogueAudioController.importRecording(lineId, localWaveFixture, "退出测试", "本人", "unknown", ""))
        verify(projectController.audioIoBusy)
        appWindow.close()
        verify(appWindow.visible, "导入过程中窗口直接退出")
        tryCompare(dialogueAudioController, "busy", false, 5000)
        compare(dialogueAudioController.status, "cancelled")
        compare(projectController.dialogueAudioSnapshot(lineId).candidates.length, 0)
    }
    function test_longPlaybackCloseAndEscape() {
        var dialog = openAudio()
        dialog.recordingFile = longWaveFixture
        edit(control(dialog.contentItem, "recordingTitle"), "长录音")
        edit(control(dialog.contentItem, "recordingSource"), "本机静音样例")
        control(dialog.contentItem, "importDialogueRecording").clicked()
        tryCompare(dialogueAudioController, "busy", false, 10000)
        compare(dialogueAudioController.status, "completed", dialogueAudioController.message)
        tryVerify(() => dialog.candidates.length === 1)
        control(dialog.contentItem, "previewWholeDialogueAudio").clicked()
        tryCompare(dialogueAudioController, "status", "playing", 10000)
        verify(projectController.audioIoBusy)
        appWindow.close(); verify(appWindow.visible)
        tryCompare(dialogueAudioController, "busy", false, 5000)
        compare(dialogueAudioController.status, "cancelled")
        verify(!projectController.audioIoBusy)
        dialog.showLine(lineId); tryCompare(dialog, "opened", true)
        control(dialog.contentItem, "previewWholeDialogueAudio").clicked()
        tryCompare(dialogueAudioController, "status", "playing", 10000)
        keyClick(Qt.Key_Escape); tryCompare(dialog, "visible", false)
        tryCompare(dialogueAudioController, "busy", false, 5000)
        compare(dialogueAudioController.status, "cancelled")
        compare(projectController.dialogueAudioSnapshot(lineId).candidates.length, 1)
    }
    function test_languageReviewAndInvalidation() {
        var dialog = openAudio(); importRecording(dialog)
        control(dialog.contentItem, "acceptDialogueAudio").clicked(); dialog.close()
        var manager = findChild(appWindow, "dialogueManagerDialog")
        control(manager.contentItem, "checkDialogueAudio").clicked()
        var review = findChild(appWindow, "dialogueAudioReviewDialog")
        tryCompare(review, "opened", true)
        control(review.contentItem, "runDialogueAudioReview").clicked()
        compare(review.report.lineCount, 1)
        compare(review.report.acceptedCount, 1)
        verify(review.report.findings.some(item => item.rule === "rights_pending"))
        verify(review.report.pendingChecks.some(item => item.title === "字幕、实际画面和口型"))
        verify(review.report.pendingChecks.some(item => item.title === "角色声音表演"))
        verify(projectController.saveDialogueLine(projectController.dialogueLineSnapshot(lineId),
            { text: "修改后需重新检查", language: "中文", speakerKind: "narration", characterId: "", delivery: {} }, false))
        compare(review.report.lineCount, undefined)
        control(review.contentItem, "runDialogueAudioReview").clicked()
        verify(review.report.findings.some(item => item.rule === "stale_audio"))
    }
    function test_accessibilityAndEscapeStops() {
        var dialog = openAudio(); importRecording(dialog)
        for (var name of ["recordingTitle", "recordingSource", "recordingRights", "audioCandidateTitle", "audioCandidateRights", "audioClipStart", "audioClipEnd", "audioPlacement", "audioShot"]) {
            var item = control(dialog.contentItem, name)
            var state = accessibilityTestProbe.accessibleState(item)
            verify(state.name.length > 0 && state.focusable, name + " 缺少辅助技术名称或焦点")
        }
        var target = control(dialog.contentItem, "recordingTitle")
        for (var index = 0; index < 45 && !target.activeFocus; ++index) keyClick(Qt.Key_Tab)
        verify(target.activeFocus, "键盘无法到达录音名称")
        appWindow.width = 820; appWindow.height = 660
        target = control(dialog.contentItem, "audioPlacement")
        target.forceActiveFocus(Qt.TabFocusReason); wait(100)
        var scroll = control(dialog.contentItem, "dialogueAudioScroll")
        var point = target.mapToItem(scroll, 0, 0)
        verify(point.y >= -1 && point.y + target.height <= scroll.height + 1, "键盘焦点被滚动区域裁剪")
        control(dialog.contentItem, "previewWholeDialogueAudio").clicked()
        tryCompare(dialogueAudioController, "status", "playing", 5000)
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
        tryCompare(dialogueAudioController, "busy", false, 5000)
        compare(dialogueAudioController.status, "cancelled")
    }
}
