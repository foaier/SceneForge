import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "VoiceProfileWorkflow"
    when: windowShown
    property var appWindow: null
    property string characterId: ""
    Component { id: mainComponent; SceneForgeApp.Main { visible: true; width: 1000; height: 700 } }
    function control(item, name) {
        var found = findChild(item, name)
        if (found) return found
        if (item.objectName === name) return item
        for (var child of (item.children || [])) {
            found = control(child, name)
            if (found) return found
        }
        return null
    }
    function edit(field, text) { field.remove(0, field.length); field.insert(0, text) }
    function init() {
        failOnWarning(/file:.*VoiceProfileDialog.qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/voice-ui-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("声音设定验证", "", "series"))
        verify(projectController.createBibleItem("character", "林岚", ""))
        characterId = projectController.bibleItems[0].id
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
    function openDialog() {
        var entry = control(appWindow.contentItem, "editVoiceProfile_" + characterId)
        verify(entry !== null && entry.visible, "角色卡缺少声音设定入口")
        entry.clicked()
        var dialog = findChild(appWindow, "voiceProfileDialog")
        tryCompare(dialog, "opened", true)
        return dialog
    }
    function test_saveCancelAndReopen() {
        var dialog = openDialog()
        edit(control(dialog.contentItem, "voiceProfile_traits"), "温暖、低沉")
        edit(control(dialog.contentItem, "voiceProfile_dialogueExample"), "我会等到天亮。")
        verify(dialog.dirty)
        verify(!control(dialog.contentItem, "voiceProfileScope").enabled)
        control(dialog.contentItem, "saveVoiceProfile").clicked()
        tryCompare(dialog, "visible", false)
        var path = projectController.currentProjectPath
        verify(projectController.closeProject() && projectController.openProject(path))
        dialog = openDialog()
        compare(control(dialog.contentItem, "voiceProfile_traits").text, "温暖、低沉")
        waitForRendering(appWindow.contentItem)
        grabImage(appWindow.contentItem).save(documentImportScreenshotPath + ".voice-profiles.png")
        edit(control(dialog.contentItem, "voiceProfile_traits"), "未保存的变化")
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
        dialog = openDialog()
        compare(control(dialog.contentItem, "voiceProfile_traits").text, "温暖、低沉")
        dialog.close()
    }
    function test_episodeOverrideAndLanguageIsolation() {
        verify(projectController.saveVoiceProfile(projectController.voiceProfileSnapshot(characterId, "中文", false), { traits: "作品基调" }))
        var dialog = openDialog()
        var scope = control(dialog.contentItem, "voiceProfileScope")
        scope.currentIndex = 1
        scope.activated(1)
        verify(dialog.baseline.inherited)
        verify(control(dialog.contentItem, "voiceProfileScopeSummary").text.indexOf("沿用作品设定") >= 0)
        edit(control(dialog.contentItem, "voiceProfile_traits"), "本集回忆音色")
        dialog.apply(false)
        tryCompare(dialog, "visible", false)
        dialog = openDialog()
        compare(control(dialog.contentItem, "voiceProfile_traits").text, "作品基调")
        scope = control(dialog.contentItem, "voiceProfileScope")
        scope.currentIndex = 1
        scope.activated(1)
        compare(control(dialog.contentItem, "voiceProfile_traits").text, "本集回忆音色")
        control(dialog.contentItem, "restoreProjectVoiceProfile").clicked()
        tryCompare(dialog, "visible", false)
        compare(projectController.voiceProfileSnapshot(characterId, "中文", true).effective.settings.traits, "作品基调")
        dialog = openDialog()
        var language = control(dialog.contentItem, "voiceProfileLanguage")
        edit(language, "English")
        language.editingFinished()
        compare(control(dialog.contentItem, "voiceProfile_traits").text, "")
        edit(control(dialog.contentItem, "voiceProfile_pronunciation"), "Lin Lan")
        dialog.apply(false)
        tryCompare(dialog, "visible", false)
        compare(projectController.voiceProfileSnapshot(characterId, "English", false).effective.settings.pronunciation, "Lin Lan")
        compare(projectController.voiceProfileSnapshot(characterId, "中文", false).effective.settings.traits, "作品基调")
    }
    function test_keyboardAndStaleScope() {
        var dialog = openDialog()
        var traits = control(dialog.contentItem, "voiceProfile_traits")
        for (var i = 0; i < 25 && !traits.activeFocus; ++i) keyClick(Qt.Key_Tab)
        verify(traits.activeFocus, "键盘无法到达声音特征")
        keyClick(Qt.Key_W)
        verify(dialog.dirty)
        verify(projectController.createEpisode("第二集"))
        dialog.apply(false)
        verify(dialog.visible && dialog.localError.indexOf("已变化") >= 0)
        compare(projectController.voiceProfiles.length, 0)
        dialog.close()
    }
    function test_invalidLanguageCanBeCorrected() {
        var dialog = openDialog()
        var language = control(dialog.contentItem, "voiceProfileLanguage")
        edit(language, "")
        language.editingFinished()
        verify(!control(dialog.contentItem, "saveVoiceProfile").enabled)
        verify(control(dialog.contentItem, "voiceProfile_traits").readOnly)
        verify(language.enabled)
        edit(language, "English")
        language.editingFinished()
        verify(control(dialog.contentItem, "saveVoiceProfile").enabled)
        verify(!control(dialog.contentItem, "voiceProfile_traits").readOnly)
        dialog.close()
    }
}
