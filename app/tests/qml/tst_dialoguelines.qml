import QtQuick
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "DialogueLineWorkflow"
    when: windowShown
    property var appWindow: null
    property string characterId: ""
    property string blockId: ""
    Component { id: mainComponent; SceneForgeApp.Main { visible: true; width: 1100; height: 760 } }
    function control(item, name) {
        var found = findChild(item, name)
        if (found) return found
        if (item.objectName === name) return item
        for (var child of (item.children || [])) { found = control(child, name); if (found) return found }
        return null
    }
    function edit(field, text) { field.remove(0, field.length); field.insert(0, text) }
    function init() {
        failOnWarning(/file:.*Dialogue.*Dialog.qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/dialogue-ui-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("逐句对白", "", "series"))
        verify(projectController.createBibleItem("character", "林岚", ""))
        characterId = projectController.bibleItems[0].id
        blockId = projectController.scriptBlocks[0].id
        verify(projectController.updateScriptBlock(blockId, "dialogue", "等到天亮。"))
        appWindow = mainComponent.createObject(null)
        verify(appWindow !== null)
        appWindow.requestActivate()
        tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        if (appWindow) appWindow.destroy()
        appWindow = null
        projectController.retrySave()
        tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }
    function manager() {
        var entry = control(appWindow.contentItem, "openDialogueManager")
        verify(entry !== null && entry.visible)
        entry.clicked()
        var dialog = findChild(appWindow, "dialogueManagerDialog")
        tryCompare(dialog, "opened", true)
        return dialog
    }
    function editor() {
        var dialog = findChild(appWindow, "dialogueEditorDialog")
        tryCompare(dialog, "opened", true)
        return dialog
    }
    function test_sourceTranslationAndReview() {
        var list = manager()
        control(list.contentItem, "createDialogueFromScript").clicked()
        var dialog = editor()
        compare(control(dialog.contentItem, "dialogueText").text, "等到天亮。")
        control(dialog.contentItem, "dialogueSpeaker").currentIndex = 2
        edit(control(dialog.contentItem, "dialogueText"), "我会等到天亮。")
        var tone = control(dialog.contentItem, "dialogue_tone")
        edit(tone, "克制而坚定")
        tone.textEdited()
        dialog.save()
        tryCompare(dialog, "visible", false)
        compare(projectController.dialogueLines.length, 1)
        var originalId = projectController.dialogueLines[0].id
        compare(projectController.dialogueLines[0].delivery.tone, "克制而坚定")
        verify(projectController.createBibleItem("localization_term", "天亮", ""))
        var term = projectController.bibleItems.find(item => item.itemType === "localization_term" && item.name === "天亮")
        verify(term !== undefined)
        // QVariant 列表会在新增条目后重排；保存身份值，避免旧列表引用指向新条目。
        var termId = term.id
        verify(projectController.updateBibleItemDetail(termId, "sourceLanguage", "中文"))
        verify(projectController.updateBibleItemDetail(termId, "targetLanguage", "English"))
        verify(projectController.updateBibleItemDetail(termId, "translatedTerm", "dawn"))
        verify(projectController.updateBibleItemDetail(termId, "tone", "自然口语"))
        verify(projectController.createBibleItem("localization_term", "天亮", ""))
        var frenchTerm = projectController.bibleItems.find(item => item.itemType === "localization_term"
            && item.name === "天亮" && item.id !== termId)
        verify(frenchTerm !== undefined, "相同原文应允许建立另一目标语言词条")
        verify(projectController.updateBibleItemDetail(frenchTerm.id, "sourceLanguage", "中文"))
        verify(projectController.updateBibleItemDetail(frenchTerm.id, "targetLanguage", "French"))
        verify(projectController.updateBibleItemDetail(frenchTerm.id, "translatedTerm", "aube"))
        verify(projectController.createBibleItem("localization_term", "天", ""))
        var otherLanguageTerm = projectController.bibleItems.find(item => item.itemType === "localization_term" && item.name === "天")
        verify(otherLanguageTerm !== undefined)
        verify(projectController.updateBibleItemDetail(otherLanguageTerm.id, "sourceLanguage", "Japanese"))
        verify(projectController.updateBibleItemDetail(otherLanguageTerm.id, "targetLanguage", "English"))
        verify(projectController.updateBibleItemDetail(otherLanguageTerm.id, "translatedTerm", "sky"))
        control(list.contentItem, "translateDialogue_" + originalId).clicked()
        dialog = editor()
        edit(control(dialog.contentItem, "dialogueLanguage"), "English")
        var translationText = control(dialog.contentItem, "dialogueText")
        compare(translationText.text, "", "词汇表不应自动覆盖或生成译文")
        tryVerify(function() { return dialog.glossaryMatches.length === 1
            && dialog.glossaryMatches[0].source === "天亮" && dialog.glossaryMatches[0].target === "dawn" })
        edit(control(dialog.contentItem, "dialogueLanguage"), "French")
        compare(control(dialog.contentItem, "dialogueLanguage").text, "French")
        tryVerify(function() { return dialog.glossaryMatches.length === 1
            && dialog.glossaryMatches[0].source === "天亮" && dialog.glossaryMatches[0].target === "aube" })
        edit(control(dialog.contentItem, "dialogueLanguage"), "English")
        tryVerify(function() { return dialog.glossaryMatches.length === 1 && dialog.glossaryMatches[0].target === "dawn" })
        edit(translationText, "I'll wait until ")
        translationText.cursorPosition = translationText.length
        control(dialog.contentItem, "applyGlossary_天亮").clicked()
        compare(translationText.text, "I'll wait until dawn")
        translationText.insert(translationText.cursorPosition, ".")
        control(dialog.contentItem, "translationPurpose").currentIndex = 3
        control(dialog.contentItem, "translationCharacterLimit").value = 8
        control(dialog.contentItem, "translationTargetDuration").value = 500
        compare(dialog.translationFit.valid, true)
        verify(dialog.translationFit.overflowUtf16Index >= 0)
        control(dialog.contentItem, "locateTranslationOverflow").clicked()
        compare(translationText.selectionStart, 8)
        dialog.save()
        tryCompare(dialog, "visible", false)
        compare(projectController.dialogueLines.length, 2)
        compare(projectController.dialogueLines[1].translationSettings.purpose, "length_limited")
        var translationId = projectController.dialogueLines[1].id
        control(list.contentItem, "acceptTranslation_" + translationId).clicked()
        compare(projectController.dialogueLines[1].translationStatus, "accepted")
        control(list.contentItem, "rejectTranslation_" + translationId).clicked()
        compare(projectController.dialogueLines[1].translationStatus, "rejected")
        control(list.contentItem, "retranslateDialogue_" + translationId).clicked()
        dialog = editor()
        compare(control(dialog.contentItem, "dialogueLanguage").text, "English")
        compare(control(dialog.contentItem, "translationCharacterLimit").value, 8)
        compare(control(dialog.contentItem, "dialogueText").text, "")
        dialog.close()
        compare(projectController.scriptBlocks[0].text, "等到天亮。")
        verify(projectController.updateScriptBlock(blockId, "dialogue", "黎明前回来。"))
        control(list.contentItem, "editDialogue_" + originalId).clicked()
        dialog = editor()
        compare(dialog.line.sourceStatus, "changed")
        var acknowledgement = control(dialog.contentItem, "acknowledgeDialogueSource")
        verify(acknowledgement.visible)
        acknowledgement.checked = true
        edit(control(dialog.contentItem, "dialogueText"), "我在黎明前回来。")
        dialog.save()
        tryCompare(dialog, "visible", false)
        verify(projectController.dialogueLines[1].translationStale)
        control(list.contentItem, "editDialogue_" + projectController.dialogueLines[1].id).clicked()
        dialog = editor()
        waitForRendering(appWindow.contentItem)
        grabImage(appWindow.contentItem).save(documentImportScreenshotPath + ".dialogue.png")
        dialog.close()
        list.close()
    }
    function test_cancelStaleAndKeyboard() {
        var list = manager()
        control(list.contentItem, "createManualDialogue").clicked()
        var dialog = editor()
        var text = control(dialog.contentItem, "dialogueText")
        for (var i = 0; i < 30 && !text.activeFocus; ++i) keyClick(Qt.Key_Tab)
        verify(text.activeFocus, "键盘无法到达台词编辑区")
        keyClick(Qt.Key_A)
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
        compare(projectController.dialogueLines.length, 0)
        control(list.contentItem, "createDialogueFromScript").clicked()
        dialog = editor()
        edit(control(dialog.contentItem, "dialogueText"), "未保存台词")
        verify(projectController.updateScriptBlock(blockId, "dialogue", "来源在另一处被修改"))
        dialog.save()
        verify(dialog.visible && dialog.localError.indexOf("已变化") >= 0)
        compare(control(dialog.contentItem, "dialogueText").text, "未保存台词")
        compare(projectController.dialogueLines.length, 0)
        dialog.close()
        list.close()
    }
    function test_emptyValidationAndReopen() {
        var list = manager()
        control(list.contentItem, "createManualDialogue").clicked()
        var dialog = editor()
        dialog.save()
        verify(dialog.visible && dialog.localError.length > 0)
        edit(control(dialog.contentItem, "dialogueText"), "窗外响起钟声。")
        control(dialog.contentItem, "dialogueSpeaker").currentIndex = 1
        dialog.save()
        tryCompare(dialog, "visible", false)
        list.close()
        var path = projectController.currentProjectPath
        verify(projectController.closeProject() && projectController.openProject(path))
        list = manager()
        control(list.contentItem, "editDialogue_" + projectController.dialogueLines[0].id).clicked()
        dialog = editor()
        compare(control(dialog.contentItem, "dialogueText").text, "窗外响起钟声。")
        compare(dialog.line.speakerKind, "narration")
        dialog.close()
        list.close()
    }
    function test_voiceReferenceAndAccessibleFields() {
        verify(projectController.saveVoiceProfile(projectController.voiceProfileSnapshot(characterId, "中文", false), { traits: "温暖", dialogueExample: "我会等到天亮。" }))
        verify(projectController.saveVoiceProfile(projectController.voiceProfileSnapshot(characterId, "English", false), { pronunciation: "Lin Lan" }))
        var list = manager()
        control(list.contentItem, "createDialogueFromScript").clicked()
        var dialog = editor()
        control(dialog.contentItem, "dialogueSpeaker").currentIndex = 2
        var reference = control(dialog.contentItem, "dialogueVoiceReference")
        verify(reference.text.indexOf("温暖") >= 0 && reference.text.indexOf("我会等到天亮。") >= 0)
        edit(control(dialog.contentItem, "dialogueLanguage"), "English")
        verify(reference.text.indexOf("Lin Lan") >= 0 && reference.text.indexOf("温暖") < 0)
        for (var key of ["dialogueLanguage", "dialogueSpeaker", "dialogueText", "dialogue_tone", "dialogue_emotion", "dialogue_pauses", "dialogue_emphasis", "dialogue_pronunciation", "dialogue_pace"]) {
            var field = control(dialog.contentItem, key)
            var state = accessibilityTestProbe.accessibleState(field)
            verify(state.name.length > 0 && state.focusable && !state.disabled, "辅助技术不可读取或聚焦 " + key)
        }
        dialog.close()
        list.close()
    }
}
