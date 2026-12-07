import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "VoiceAuthorizationWorkflow"
    when: windowShown
    property var appWindow: null
    Component { id: mainComponent; SceneForgeApp.Main { visible: true; width: 1150; height: 950 } }
    function control(item, name) {
        var found = findChild(item, name)
        if (found) return found
        if (item.objectName === name) return item
        for (var child of (item.children || [])) { found = control(child, name); if (found) return found }
        return null
    }
    function edit(item, value) { item.remove(0, item.length); item.insert(0, value); item.textEdited() }
    function init() {
        failOnWarning(/file:.*VoiceAuthorizationDialog.qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/authorization-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("声音授权", "", "series"))
        appWindow = mainComponent.createObject(null); verify(appWindow !== null)
        appWindow.requestActivate(); tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        if (appWindow) appWindow.destroy()
        appWindow = null
        projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }
    function openManager() {
        control(appWindow.contentItem, "openVoiceAuthorizations").clicked()
        var dialog = findChild(appWindow, "voiceAuthorizationDialog"); tryCompare(dialog, "opened", true)
        return dialog
    }
    function fill(dialog) {
        edit(control(dialog.contentItem, "voiceAuthorizationName"), "我的声音")
        edit(control(dialog.contentItem, "voiceAuthorizationOwner"), "本人")
        var relationship = control(dialog.contentItem, "voiceAuthorizationRelationship"); relationship.currentIndex = 1; relationship.activated(1)
        edit(control(dialog.contentItem, "voiceAuthorizationSource"), "本人录音")
        edit(control(dialog.contentItem, "voiceAuthorizationEvidence"), "本人同意为这部作品使用")
        edit(control(dialog.contentItem, "voiceAuthorizationUsage"), "本作品对白，尚不确认商业用途")
        var purpose = control(dialog.contentItem, "voicePurpose_dialogue"); purpose.checked = true; purpose.toggled()
        var expiry = control(dialog.contentItem, "voiceAuthorizationNoExpiry"); expiry.checked = true; expiry.toggled()
        control(dialog.contentItem, "saveVoiceAuthorization").clicked(); compare(dialog.localError, "")
        verify(dialog.recordId.length > 0)
    }
    function confirm(dialog) {
        control(dialog.contentItem, "confirmVoiceAuthorization").clicked()
        var confirmation = findChild(appWindow, "confirmVoiceAuthorizationDialog"); tryCompare(confirmation, "opened", true)
        verify(!confirmation.standardButton(Dialog.Ok).enabled)
        var consent = control(confirmation.contentItem, "voiceExplicitConsent"); consent.checked = true; consent.toggled()
        verify(confirmation.standardButton(Dialog.Ok).enabled); confirmation.accept()
        compare(dialog.localError, "")
    }
    function test_confirmChangeRevokeAndReopen() {
        var dialog = openManager(); fill(dialog)
        verify(!projectController.checkVoiceAuthorization(dialog.recordId, "dialogue", false).allowed)
        confirm(dialog)
        verify(projectController.checkVoiceAuthorization(dialog.recordId, "dialogue", false).allowed)
        verify(!projectController.checkVoiceAuthorization(dialog.recordId, "dialogue", true).allowed)
        edit(control(dialog.contentItem, "voiceAuthorizationUsage"), "新使用范围")
        control(dialog.contentItem, "saveVoiceAuthorization").clicked()
        verify(!projectController.checkVoiceAuthorization(dialog.recordId, "dialogue", false).allowed)
        confirm(dialog)
        edit(control(dialog.contentItem, "voiceAuthorizationRevokeReason"), "本人撤回")
        control(dialog.contentItem, "revokeVoiceAuthorization").clicked()
        compare(projectController.checkVoiceAuthorization(dialog.recordId, "dialogue", false).status, "revoked")
        var id = dialog.recordId, path = projectController.currentProjectPath
        dialog.close(); verify(projectController.closeProject()); verify(projectController.openProject(path))
        compare(projectController.checkVoiceAuthorization(id, "dialogue", false).status, "revoked")
    }
    function test_invalidAndStaleDraftPreserved() {
        var dialog = openManager(); fill(dialog)
        var expiry = control(dialog.contentItem, "voiceAuthorizationNoExpiry"); expiry.checked = false; expiry.toggled()
        edit(control(dialog.contentItem, "voiceAuthorizationExpiry"), "2027-02-30 12:00")
        control(dialog.contentItem, "saveVoiceAuthorization").clicked(); verify(dialog.localError.length > 0 && dialog.dirty)
        compare(control(dialog.contentItem, "voiceAuthorizationExpiry").text, "2027-02-30 12:00")
        expiry.checked = true; expiry.toggled()
        var current = projectController.voiceAuthorizationSnapshot(dialog.recordId)
        verify(projectController.revokeVoiceAuthorization(current, "另一窗口撤销"))
        edit(control(dialog.contentItem, "voiceAuthorizationName"), "待保留草稿")
        control(dialog.contentItem, "saveVoiceAuthorization").clicked()
        verify(dialog.localError.indexOf("已变化") >= 0)
        compare(control(dialog.contentItem, "voiceAuthorizationName").text, "待保留草稿")
    }
    function test_keyboardAndAccessibleFields() {
        var dialog = openManager(); fill(dialog)
        for (var name of ["voiceAuthorizationName", "voiceAuthorizationOwner", "voiceAuthorizationRelationship", "voiceAuthorizationSource", "voiceAuthorizationEvidence", "voiceAuthorizationUsage", "voiceAuthorizationCommercial"]) {
            var state = accessibilityTestProbe.accessibleState(control(dialog.contentItem, name))
            verify(state.name.length > 0 && state.focusable, name)
        }
        appWindow.width = 850; appWindow.height = 680
        var target = control(dialog.contentItem, "voiceAuthorizationCommercial")
        target.forceActiveFocus(Qt.TabFocusReason); wait(120)
        var scroll = control(dialog.contentItem, "voiceAuthorizationScroll"), point = target.mapToItem(scroll, 0, 0)
        verify(point.y >= -1 && point.y + target.height <= scroll.height + 1, "焦点被裁剪")
        waitForRendering(appWindow.contentItem)
        grabImage(appWindow.contentItem).save(documentImportScreenshotPath + ".voice-authorization.png")
        keyClick(Qt.Key_Escape); tryCompare(dialog, "visible", false)
    }
    function findText(item, text) {
        if (item.text === text) return item
        for (var child of (item.children || [])) { var found = findText(child, text); if (found) return found }
        return null
    }
    function test_assetLinksAndPollingPreserveFocus() {
        verify(projectController.saveDialogueLine(projectController.newDialogueSnapshot("", "", ""),
            { text: "授权关联样例", language: "中文", speakerKind: "narration", characterId: "", delivery: {} }, false))
        var line = projectController.dialogueLines[0].id
        verify(dialogueAudioController.importRecording(line, localWaveFixture, "样例录音", "本人", "authorized", "原创样例"))
        tryCompare(dialogueAudioController, "busy", false, 10000)
        compare(dialogueAudioController.status, "completed", dialogueAudioController.message)
        var dialog = openManager(); fill(dialog); confirm(dialog)
        control(dialog.contentItem, "linkVoiceAuthorizationAsset").clicked()
        compare(dialog.currentAssets.length, 1, dialog.localError)
        verify(dialog.currentAssets[0].needsReview, "对白用途不能自动覆盖旁白")
        var button = findText(dialog.contentItem, "移除关联")
        verify(button !== null); button.forceActiveFocus(Qt.TabFocusReason)
        wait(1300)
        verify(button.activeFocus, "轮询到期状态时丢失了资产行焦点")
        button.clicked(); compare(dialog.currentAssets.length, 0)
        compare(projectController.dialogueAudioSnapshot(line).candidates.length, 1)
    }
}
