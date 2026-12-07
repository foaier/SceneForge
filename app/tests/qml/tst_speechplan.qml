import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "SpeechPlanWorkflow"
    when: windowShown
    property var appWindow: null
    property string lineId: ""
    Component { id: mainComponent; SceneForgeApp.Main { visible: true; width: 1100; height: 960 } }
    function control(item, name) {
        var found = findChild(item, name)
        if (found) return found
        if (item.objectName === name) return item
        for (var child of (item.children || [])) { found = control(child, name); if (found) return found }
        return null
    }
    function init() {
        failOnWarning(/file:.*(SpeechPlan|NativeSpeech|DialogueAudio|AudioCandidate).*qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/speech-plan-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("逐句朗读控制", "", "series"))
        verify(projectController.saveDialogueLine(projectController.newDialogueSnapshot("", "", ""),
            {text: "明天，车站见。", language: "中文", speakerKind: "narration", characterId: "", delivery: {emotion: "平静"}}, false))
        lineId = projectController.dialogueLines[0].id
        appWindow = mainComponent.createObject(null); verify(appWindow !== null)
        appWindow.requestActivate(); tryCompare(appWindow, "active", true)
        control(appWindow.contentItem, "openDialogueManager").clicked()
        var manager = findChild(appWindow, "dialogueManagerDialog"); tryCompare(manager, "opened", true)
        control(manager.contentItem, "audioDialogue_" + lineId).clicked()
        tryCompare(findChild(appWindow, "dialogueAudioDialog"), "opened", true)
    }
    function cleanup() {
        speechGenerationController.discard(); tryCompare(speechGenerationController, "busy", false, 10000)
        if (appWindow) appWindow.destroy()
        appWindow = null
        projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }
    function openPlan() {
        var candidate = findChild(appWindow, "dialogueAudioDialog")
        control(candidate.contentItem, "openSpeechPlan").clicked()
        var dialog = findChild(candidate, "speechPlanDialog"); tryCompare(dialog, "opened", true)
        return dialog
    }
    function configure(dialog) {
        control(dialog.contentItem, "speechPlanPitch").value = 4
        control(dialog.contentItem, "speechPlanBefore").value = 200
        var original = control(dialog.contentItem, "speechSegmentText_0")
        original.cursorPosition = 3
        var split = control(dialog.contentItem, "splitSpeechSegment_0"); verify(split.enabled); split.clicked()
        tryVerify(() => control(dialog.contentItem, "speechSegmentText_1") !== null)
        var alias = control(dialog.contentItem, "speechSegmentAlias_0")
        alias.text = "天亮以后，"; alias.textEdited()
        var emphasis = control(dialog.contentItem, "speechSegmentEmphasis_0")
        emphasis.checked = true; emphasis.toggled()
        var pause = control(dialog.contentItem, "speechSegmentPause_0")
        pause.value = 500; pause.valueModified()
    }
    function test_saveReopenActualGenerationAndClear() {
        var dialog = openPlan(); configure(dialog)
        compare(projectController.dialogueLines[0].speechPlan, undefined)
        control(dialog.contentItem, "saveSpeechPlan").clicked(); tryCompare(dialog, "visible", false)
        var saved = projectController.dialogueLines[0].speechPlan
        compare(saved.pitch, 4); compare(saved.segments.length, 2)
        compare(saved.segments[0].spokenText, "天亮以后，"); compare(saved.segments[0].pauseAfterMs, 500)
        verify(saved.segments[0].emphasis); compare(projectController.dialogueLines[0].text, "明天，车站见。")
        dialog = openPlan(); compare(control(dialog.contentItem, "speechSegmentAlias_0").text, "天亮以后，")
        control(dialog.contentItem, "speechPlanPitch").value = -6; control(dialog.contentItem, "cancelSpeechPlan").clicked()
        tryCompare(dialog, "visible", false); compare(projectController.dialogueLines[0].speechPlan.pitch, 4)
        var candidate = findChild(appWindow, "dialogueAudioDialog")
        control(candidate.contentItem, "openNativeSpeech").clicked()
        var native = findChild(candidate, "nativeSpeechDialog"); tryCompare(native, "opened", true)
        tryCompare(speechGenerationController, "busy", false, 10000)
        var voice = control(native.contentItem, "nativeSpeechVoice")
        voice.currentIndex = speechGenerationController.voices.findIndex(item => item.language === "zh-CN"); verify(voice.currentIndex >= 0)
        verify(control(native.contentItem, "nativeSpeechPlanSummary").text.indexOf("天亮以后，") >= 0)
        control(native.contentItem, "nativeSpeechAcknowledged").checked = true
        control(native.contentItem, "generateNativeSpeech").clicked(); tryCompare(speechGenerationController, "busy", false, 15000)
        verify(speechGenerationController.previewReady, speechGenerationController.message)
        compare(speechGenerationController.previewInfo.speechPlan.pitch, 4)
        control(native.contentItem, "retainNativeSpeech").clicked(); tryCompare(speechGenerationController, "busy", false, 10000)
        compare(speechGenerationController.status, "completed", speechGenerationController.message)
        native.close(); tryCompare(native, "visible", false)
        verify(control(candidate.contentItem, "speechPlanOrigin").text.indexOf("500 毫秒") >= 0)
        dialog = openPlan(); control(dialog.contentItem, "clearSpeechPlan").clicked(); tryCompare(dialog, "visible", false)
        compare(projectController.dialogueLines[0].speechPlan, undefined)
        verify(projectController.dialogueAudioSnapshot(lineId).candidates[0].stale)
        compare(projectController.dialogueAudioSnapshot(lineId).candidates[0].generation.speechPlan.pitch, 4)
    }
    function test_stalePlanRequiresRebuildAndWindowCannotOverwrite() {
        var dialog = openPlan(); configure(dialog)
        control(dialog.contentItem, "saveSpeechPlan").clicked(); tryCompare(dialog, "visible", false)
        verify(projectController.saveDialogueLine(projectController.dialogueLineSnapshot(lineId),
            {text: "当前台词已改。", language: "中文", speakerKind: "narration", characterId: "", delivery: {}}, false))
        dialog = openPlan(); verify(dialog.stale)
        verify(control(dialog.contentItem, "speechPlanStale").visible)
        verify(!control(dialog.contentItem, "saveSpeechPlan").enabled)
        compare(control(dialog.contentItem, "speechSegmentAlias_0").text, "天亮以后，")
        control(dialog.contentItem, "rebuildSpeechPlan").clicked(); verify(!dialog.stale)
        compare(control(dialog.contentItem, "speechSegmentText_0").text, "当前台词已改。")
        control(dialog.contentItem, "saveSpeechPlan").clicked(); tryCompare(dialog, "visible", false)
        compare(projectController.dialogueLines[0].speechPlan.sourceText, "当前台词已改。")
        dialog = openPlan()
        verify(projectController.saveDialogueLine(projectController.dialogueLineSnapshot(lineId),
            {text: "其他窗口再次修改。", language: "中文", speakerKind: "narration", characterId: "", delivery: {}}, false))
        control(dialog.contentItem, "saveSpeechPlan").clicked()
        verify(dialog.visible && dialog.localError.length > 0)
        compare(projectController.dialogueLines[0].speechPlan.sourceText, "当前台词已改。")
    }
    function test_keyboardScaleAndCancel() {
        var dialog = openPlan(); configure(dialog)
        for (var name of ["speechPlanPitch", "speechPlanBefore", "speechSegmentText_1", "speechSegmentAlias_1", "speechSegmentEmphasis_1", "speechSegmentPause_1"]) {
            var state = accessibilityTestProbe.accessibleState(control(dialog.contentItem, name))
            verify(state.name.length > 0 && state.focusable, name + " 无辅助技术名称或焦点")
        }
        var target = control(dialog.contentItem, "speechSegmentAlias_0")
        for (var i = 0; i < 40 && !target.activeFocus; ++i) keyClick(Qt.Key_Tab)
        verify(target.activeFocus)
        appWindow.width = 820; appWindow.height = 660
        target = control(dialog.contentItem, "speechSegmentAlias_1"); target.forceActiveFocus(Qt.TabFocusReason); wait(100)
        var scroll = control(dialog.contentItem, "speechPlanScroll"), point = target.mapToItem(scroll, 0, 0)
        verify(point.y >= -1 && point.y + target.height <= scroll.height + 1, "朗读控制焦点被裁剪")
        appWindow.width = 1100; appWindow.height = 960; waitForRendering(appWindow.contentItem)
        var capture = accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".speech-plan.png")
        verify(capture.saved); compare(capture.width, Math.round(appWindow.width * capture.ratio))
        compare(capture.height, Math.round(appWindow.height * capture.ratio))
        keyClick(Qt.Key_Escape); tryCompare(dialog, "visible", false)
        compare(projectController.dialogueLines[0].speechPlan, undefined)
    }
}
