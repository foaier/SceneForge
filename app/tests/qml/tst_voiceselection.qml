import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "VoiceSelectionWorkflow"
    when: windowShown
    property var appWindow: null
    property string characterId: ""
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
        failOnWarning(/file:.*(VoiceSelection|VoiceProfile|NativeSpeech|DialogueAudio|AudioCandidate).*qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/voice-selection-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("角色实际声音", "", "series"))
        verify(projectController.createBibleItem("character", "林岚", ""))
        characterId = projectController.bibleItems[0].id
        verify(projectController.saveDialogueLine(projectController.newDialogueSnapshot("", "", ""),
            { text: "天亮后，车站见。", language: "中文", speakerKind: "character", characterId: characterId, delivery: {} }, false))
        lineId = projectController.dialogueLines[0].id
        verify(speechGenerationController.refreshVoices()); tryCompare(speechGenerationController, "busy", false, 10000)
        verify(speechGenerationController.voices.length > 0, "实际系统声音不可用")
        var voice = speechGenerationController.voices.find(item => item.language === "zh-CN") || speechGenerationController.voices[0]
        verify(speechGenerationController.saveDefaults(voice.id, 0))
        verify(speechGenerationController.prepare(lineId) && speechGenerationController.generate(voice.id, -2, true))
        tryCompare(speechGenerationController, "busy", false, 15000)
        verify(speechGenerationController.retain("低速角色候选")); tryCompare(speechGenerationController, "busy", false, 10000)
        compare(speechGenerationController.status, "completed", speechGenerationController.message)
        candidateId = projectController.dialogueAudioSnapshot(lineId).candidates[0].id
        appWindow = mainComponent.createObject(null); verify(appWindow !== null)
        appWindow.requestActivate(); tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        dialogueAudioController.cancel(); tryCompare(dialogueAudioController, "busy", false, 10000)
        speechBatchController.discard(); tryCompare(speechBatchController, "busy", false, 10000)
        speechGenerationController.discard(); tryCompare(speechGenerationController, "busy", false, 10000)
        if (appWindow) appWindow.destroy()
        appWindow = null
        projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }
    function openCandidate() {
        var candidate = findChild(appWindow, "dialogueAudioDialog")
        if (candidate.opened) return candidate
        var manager = findChild(appWindow, "dialogueManagerDialog")
        if (!manager.opened) {
            control(appWindow.contentItem, "openDialogueManager").clicked()
            tryCompare(manager, "opened", true)
        }
        control(manager.contentItem, "audioDialogue_" + lineId).clicked()
        tryCompare(candidate, "opened", true)
        return candidate
    }
    function openSelection() {
        var candidate = openCandidate(), button = control(candidate.contentItem, "selectCandidateRoleVoice")
        verify(button.visible && button.enabled)
        button.clicked()
        var dialog = findChild(candidate, "voiceSelectionDialog"); tryCompare(dialog, "opened", true)
        return dialog
    }
    function profile() {
        findChild(appWindow, "dialogueAudioDialog").close()
        findChild(appWindow, "dialogueManagerDialog").close()
        var dialog = findChild(appWindow, "voiceProfileDialog")
        dialog.showCharacter(characterId); tryCompare(dialog, "opened", true)
        return dialog
    }
    function test_confirmDefaultAndTemporaryOverride() {
        var dialog = openSelection()
        compare(projectController.voiceProfiles.length, 0)
        control(dialog.contentItem, "cancelVoiceSelection").clicked(); tryCompare(dialog, "visible", false)
        compare(projectController.voiceProfiles.length, 0)
        dialog = openSelection()
        control(dialog.contentItem, "saveVoiceSelection").clicked(); tryCompare(dialog, "visible", false)
        compare(projectController.voiceProfileSnapshot(characterId, "中文", true).effective.speechSelection.rate, -2)
        var candidate = findChild(appWindow, "dialogueAudioDialog")
        verify(candidate.selected.stale); compare(candidate.selected.status, "candidate")
        control(candidate.contentItem, "openNativeSpeech").clicked()
        var native = findChild(candidate, "nativeSpeechDialog"); tryCompare(native, "opened", true)
        tryCompare(speechGenerationController, "busy", false, 10000)
        compare(control(native.contentItem, "nativeSpeechRate").value, -2)
        verify(control(native.contentItem, "nativeSpeechPreference").text.indexOf("作品级") >= 0)
        verify(control(native.contentItem, "nativeSpeechVoice").currentIndex >= 0)
        control(native.contentItem, "nativeSpeechRate").value = 4
        control(native.contentItem, "nativeSpeechAcknowledged").checked = true
        control(native.contentItem, "generateNativeSpeech").clicked()
        tryCompare(speechGenerationController, "busy", false, 15000)
        verify(speechGenerationController.previewReady)
        control(native.contentItem, "retainNativeSpeech").clicked()
        tryCompare(speechGenerationController, "busy", false, 10000)
        compare(speechGenerationController.status, "completed", speechGenerationController.message)
        native.close(); tryCompare(native, "visible", false)
        compare(projectController.voiceProfileSnapshot(characterId, "中文", true).effective.speechSelection.rate, -2)
        var choice = control(candidate.contentItem, "dialogueAudioChoice")
        choice.currentIndex = candidate.candidates.length - 1; choice.activated(choice.currentIndex)
        verify(control(candidate.contentItem, "candidateRoleVoiceComparison").text.indexOf("不同") >= 0)
        dialog = profile()
        verify(control(dialog.contentItem, "roleSpeechSelection").text.indexOf("-2") >= 0)
        var text = control(dialog.contentItem, "voiceProfile_traits")
        text.insert(0, "温暖"); verify(dialog.dirty)
        verify(!control(dialog.contentItem, "clearRoleSpeechSelection").enabled)
        control(dialog.contentItem, "saveVoiceProfile").clicked(); tryCompare(dialog, "visible", false)
        compare(projectController.voiceProfileSnapshot(characterId, "中文", true).effective.speechSelection.rate, -2)
        dialog = profile()
        control(dialog.contentItem, "clearRoleSpeechSelection").clicked()
        var confirmation = findChild(dialog, "clearVoiceSelectionConfirmation"); tryCompare(confirmation, "opened", true)
        confirmation.accept(); tryCompare(confirmation, "visible", false)
        verify(!projectController.voiceProfileSnapshot(characterId, "中文", true).effective.speechSelection)
        compare(projectController.voiceProfileSnapshot(characterId, "中文", true).effective.settings.traits, "温暖")
    }
    function test_episodeChoiceBatchAndRestore() {
        var dialog = openSelection(), scope = control(dialog.contentItem, "voiceSelectionScope")
        scope.currentIndex = 1; scope.activated(1)
        control(dialog.contentItem, "saveVoiceSelection").clicked(); tryCompare(dialog, "visible", false)
        verify(!projectController.voiceProfileSnapshot(characterId, "中文", false).effective.speechSelection)
        compare(projectController.voiceProfileSnapshot(characterId, "中文", true).effective.speechSelection.rate, -2)
        findChild(appWindow, "dialogueAudioDialog").close()
        control(appWindow.contentItem, "openDialogueManager").clicked()
        var manager = findChild(appWindow, "dialogueManagerDialog"); tryCompare(manager, "opened", true)
        control(manager.contentItem, "openSpeechBatch").clicked()
        var batch = findChild(manager, "nativeSpeechBatchDialog"); tryCompare(batch, "opened", true)
        tryCompare(speechGenerationController, "busy", false, 10000)
        compare(control(batch.contentItem, "speechBatchRate").value, -2)
        verify(control(batch.contentItem, "speechBatchPreference").text.indexOf("本集覆盖") >= 0)
        batch.close(); manager.close()
        dialog = profile(); scope = control(dialog.contentItem, "voiceProfileScope")
        scope.currentIndex = 1; scope.activated(1)
        control(dialog.contentItem, "restoreProjectVoiceProfile").clicked(); tryCompare(dialog, "visible", false)
        compare(speechGenerationController.preferredVoice(characterId, "中文").rate, 0)
    }
    function test_staleConfirmationAndKeyboard() {
        var dialog = openSelection()
        for (var name of ["voiceSelectionScope", "previewVoiceSelection", "saveVoiceSelection"]) {
            var state = accessibilityTestProbe.accessibleState(control(dialog.contentItem, name))
            verify(state.name.length > 0 && state.focusable, name + " 无辅助技术名称或焦点")
        }
        var target = control(dialog.contentItem, "voiceSelectionScope")
        for (var i = 0; i < 30 && !target.activeFocus; ++i) keyClick(Qt.Key_Tab)
        verify(target.activeFocus, "无法以键盘到达范围选择")
        appWindow.width = 820; appWindow.height = 660; waitForRendering(appWindow.contentItem)
        verify(dialog.width <= appWindow.width && dialog.height <= appWindow.height)
        appWindow.width = 1100; appWindow.height = 900; waitForRendering(appWindow.contentItem)
        var capture = accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".voice-selection.png")
        verify(capture.saved); compare(capture.width, Math.round(appWindow.width * capture.ratio))
        compare(capture.height, Math.round(appWindow.height * capture.ratio))
        verify(projectController.saveVoiceProfile(projectController.voiceProfileSnapshot(characterId, "中文", false), { traits: "新要求" }))
        control(dialog.contentItem, "saveVoiceSelection").clicked()
        verify(dialog.visible && dialog.localError.length > 0)
        verify(!projectController.voiceProfileSnapshot(characterId, "中文", true).effective.speechSelection)
        dialog.close(); tryCompare(dialog, "visible", false)
        verify(projectController.setBibleItemCertaintyStatus(characterId, "immutable"))
        dialog = openSelection()
        verify(!control(dialog.contentItem, "saveVoiceSelection").enabled)
    }
}
