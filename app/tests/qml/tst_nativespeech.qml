import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "NativeSpeechWorkflow"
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
    function init() {
        failOnWarning(/file:.*(NativeSpeech|DialogueAudio|AiServiceSettings|AudioCandidate).*qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/native-speech-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("本机语音", "", "series"))
        verify(projectController.saveDialogueLine(projectController.newDialogueSnapshot("", "", ""),
            { text: "天亮后，我们在车站见。", language: "中文", speakerKind: "narration", characterId: "", delivery: { emotion: "难过" } }, false))
        lineId = projectController.dialogueLines[0].id
        appWindow = mainComponent.createObject(null); verify(appWindow !== null)
        appWindow.requestActivate(); tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        speechBatchController.discard(); tryCompare(speechBatchController, "busy", false, 10000)
        speechGenerationController.discard(); tryCompare(speechGenerationController, "busy", false, 10000)
        if (appWindow) appWindow.destroy()
        appWindow = null
        projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }
    function openSpeech() {
        control(appWindow.contentItem, "openDialogueManager").clicked()
        var manager = findChild(appWindow, "dialogueManagerDialog"); tryCompare(manager, "opened", true)
        control(manager.contentItem, "audioDialogue_" + lineId).clicked()
        var audio = findChild(appWindow, "dialogueAudioDialog"); tryCompare(audio, "opened", true)
        control(audio.contentItem, "openNativeSpeech").clicked()
        var dialog = findChild(audio, "nativeSpeechDialog"); tryCompare(dialog, "opened", true)
        tryCompare(speechGenerationController, "busy", false, 10000)
        verify(speechGenerationController.voices.length > 0, "本机真实声音不可用，不能关闭此验收")
        var choice = control(dialog.contentItem, "nativeSpeechVoice")
        var index = speechGenerationController.voices.findIndex(item => item.language === "zh-CN")
        choice.currentIndex = index >= 0 ? index : 0; choice.activated(choice.currentIndex)
        return dialog
    }
    function generate(dialog) {
        control(dialog.contentItem, "nativeSpeechAcknowledged").checked = true
        control(dialog.contentItem, "generateNativeSpeech").clicked()
        tryCompare(speechGenerationController, "busy", false, 15000)
        compare(speechGenerationController.status, "ready", speechGenerationController.message)
        verify(speechGenerationController.previewReady)
    }
    function test_explicitPreviewAndRetention() {
        var dialog = openSpeech()
        compare(control(dialog.contentItem, "speechRequestText").text, "天亮后，我们在车站见。")
        verify(control(dialog.contentItem, "nativeSpeechLimitations").text.indexOf("难过") >= 0)
        compare(control(dialog.contentItem, "generateNativeSpeech").enabled, false)
        generate(dialog)
        compare(projectController.dialogueAudioSnapshot(lineId).candidates.length, 0)
        verify(control(dialog.contentItem, "previewNativeSpeech").enabled)
        control(dialog.contentItem, "nativeSpeechTitle").text = "系统声音候选"
        control(dialog.contentItem, "retainNativeSpeech").clicked()
        tryCompare(speechGenerationController, "busy", false, 10000)
        compare(speechGenerationController.status, "completed", speechGenerationController.message)
        var audio = projectController.dialogueAudioSnapshot(lineId).candidates[0]
        compare(audio.status, "candidate"); compare(audio.rightsStatus, "unknown")
        compare(audio.generation.backend, "windows_sapi_desktop")
        dialog.close()
        var candidateDialog = findChild(appWindow, "dialogueAudioDialog")
        tryCompare(candidateDialog, "candidates", projectController.dialogueAudioSnapshot(lineId).candidates)
        verify(control(candidateDialog.contentItem, "speechGenerationOrigin").text.indexOf(audio.generation.voiceName) >= 0)
    }
    function test_defaultsAndTemporaryOverride() {
        var dialog = openSpeech(), rate = control(dialog.contentItem, "nativeSpeechRate")
        rate.value = -2; control(dialog.contentItem, "saveNativeSpeechDefaults").clicked()
        compare(speechGenerationController.defaultRate, -2)
        rate.value = 3; generate(dialog)
        compare(speechGenerationController.previewInfo.rate, 3)
        compare(speechGenerationController.defaultRate, -2)
        control(dialog.contentItem, "discardNativeSpeech").clicked()
        compare(speechGenerationController.previewReady, false)
        compare(projectController.dialogueAudioSnapshot(lineId).candidates.length, 0)
        dialog.close()
        findChild(appWindow, "dialogueAudioDialog").close(); findChild(appWindow, "dialogueManagerDialog").close()
        control(appWindow.contentItem, "openAiServiceSettingsButton").clicked()
        var settings = findChild(appWindow, "aiServiceSettingsDialog"); tryCompare(settings, "opened", true)
        control(settings.footer, "openNativeSpeechSettings").clicked()
        var native = findChild(settings, "nativeSpeechSettingsDialog"); tryCompare(native, "opened", true)
        tryCompare(speechGenerationController, "busy", false, 10000)
        compare(control(native.contentItem, "nativeSpeechRate").value, -2)
        compare(control(native.contentItem, "generateNativeSpeech").visible, false)
    }
    function test_staleAndEscapeCancellation() {
        var dialog = openSpeech(); generate(dialog)
        verify(projectController.saveDialogueLine(projectController.dialogueLineSnapshot(lineId),
            { text: "改过的台词", language: "中文", speakerKind: "narration", characterId: "", delivery: {} }, false))
        compare(speechGenerationController.previewReady, false)
        verify(!control(dialog.contentItem, "generateNativeSpeech").enabled)
        dialog.close(); dialog.showLine(lineId); tryCompare(dialog, "opened", true)
        tryCompare(speechGenerationController, "busy", false, 10000)
        control(dialog.contentItem, "nativeSpeechVoice").currentIndex = 0
        control(dialog.contentItem, "nativeSpeechAcknowledged").checked = true
        control(dialog.contentItem, "generateNativeSpeech").clicked()
        verify(speechGenerationController.busy)
        keyClick(Qt.Key_Escape); tryCompare(dialog, "visible", false)
        tryCompare(speechGenerationController, "busy", false, 10000)
        verify(!speechGenerationController.previewReady && !projectController.audioIoBusy)
        compare(projectController.dialogueAudioSnapshot(lineId).candidates.length, 0)
    }
    function test_keyboardAndScale() {
        var dialog = openSpeech()
        for (var name of ["speechRequestText", "nativeSpeechVoice", "nativeSpeechRate", "nativeSpeechAcknowledged"]) {
            var state = accessibilityTestProbe.accessibleState(control(dialog.contentItem, name))
            verify(state.name.length > 0 && state.focusable, name + " 无辅助技术名称或焦点")
        }
        var target = control(dialog.contentItem, "nativeSpeechVoice")
        for (var index = 0; index < 35 && !target.activeFocus; ++index) keyClick(Qt.Key_Tab)
        verify(target.activeFocus, "键盘无法到达声音选择")
        generate(dialog)
        appWindow.width = 820; appWindow.height = 660
        target = control(dialog.contentItem, "nativeSpeechTitle"); target.forceActiveFocus(Qt.TabFocusReason); wait(100)
        var scroll = control(dialog.contentItem, "nativeSpeechScroll"), point = target.mapToItem(scroll, 0, 0)
        verify(point.y >= -1 && point.y + target.height <= scroll.height + 1, "候选名称焦点被裁剪")
        appWindow.width = 1100; appWindow.height = 900; waitForRendering(appWindow.contentItem)
        var capture = accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".native-speech.png")
        verify(capture.saved); compare(capture.width, Math.round(appWindow.width * capture.ratio))
        compare(capture.height, Math.round(appWindow.height * capture.ratio))
    }
    function test_batchRangeAndRetention() {
        verify(projectController.saveDialogueLine(projectController.newDialogueSnapshot("", "", ""),
            { text: "第二句。", language: "中文", speakerKind: "narration", characterId: "", delivery: {} }, false))
        control(appWindow.contentItem, "openDialogueManager").clicked()
        var manager = findChild(appWindow, "dialogueManagerDialog"); tryCompare(manager, "opened", true)
        control(manager.contentItem, "openSpeechBatch").clicked()
        var dialog = findChild(manager, "nativeSpeechBatchDialog"); tryCompare(dialog, "opened", true)
        tryCompare(speechGenerationController, "busy", false, 10000)
        control(dialog.contentItem, "speechBatchFirst").value = 2
        control(dialog.contentItem, "speechBatchCount").value = 1
        control(dialog.contentItem, "prepareSpeechBatch").clicked()
        compare(speechBatchController.rows.length, 1)
        compare(speechBatchController.rows[0].input.text, "第二句。")
        control(dialog.contentItem, "speechBatchVoice").currentIndex = 0
        control(dialog.contentItem, "speechBatchAcknowledged").checked = true
        control(dialog.contentItem, "generateSpeechBatch").clicked()
        tryCompare(speechBatchController, "busy", false, 15000)
        verify(speechBatchController.rows[0].previewReady, speechBatchController.rows[0].message)
        compare(projectController.dialogueAudioSnapshot(lineId).candidates.length, 0)
        control(dialog.contentItem, "retainSpeechBatch_0").clicked()
        tryCompare(speechBatchController, "busy", false, 10000)
        tryVerify(() => speechBatchController.rows[0].completed)
        compare(projectController.dialogueAudioSnapshot(projectController.dialogueLines[1].id).candidates[0].status, "candidate")
        compare(projectController.dialogueAudioSnapshot(lineId).candidates.length, 0)
        keyClick(Qt.Key_Escape); tryCompare(dialog, "visible", false)
        tryVerify(() => speechBatchController.rows.length === 0)
    }
}
