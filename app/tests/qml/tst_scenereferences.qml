import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "SceneReferenceWorkflow"
    when: windowShown
    property var appWindow: null
    property string sceneId: ""
    property string characterId: ""
    property string locationId: ""
    property string propId: ""
    Component { id: mainComponent; SceneForgeApp.Main { visible: true; width: 900; height: 620 } }
    function findVisual(item, name) {
        if (item.objectName === name) return item
        if (!item.children) return null
        for (var i = 0; i < item.children.length; ++i) {
            var found = findVisual(item.children[i], name)
            if (found) return found
        }
        return null
    }
    function control(dialog, name) { return findChild(dialog, name) || findVisual(dialog.contentItem, name) }
    function activate(item) {
        verify(item !== null)
        item.forceActiveFocus(Qt.TabFocusReason)
        tryCompare(item, "activeFocus", true)
        keyClick(Qt.Key_Space)
    }
    function addBible(type, name) {
        verify(projectController.createBibleItem(type, name, "保留原文 <b>不是加粗</b>"))
        return projectController.bibleItems.find(item => item.itemType === type && item.name === name).id
    }
    function init() {
        failOnWarning(/file:.*Scene(BibleReferences|DetailsDialog).qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/scene-ref-ui-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("场次关联验证", "", "series") && projectController.createScene())
        sceneId = projectController.scenes[0].id
        characterId = addBible("character", "林岚 <主角>")
        locationId = addBible("location", "旧钟楼")
        propId = addBible("prop", "旧钟楼")
        addBible("story_rule", "不出现在场次关联中的规则")
        verify(projectController.updateBibleItemDetail(characterId, "appearance", "蓝色外套"))
        verify(projectController.addBibleItemReference(characterId, "作者笔记", "角色造型"))
        appWindow = mainComponent.createObject(null)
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
        var dialog = findChild(appWindow, "sceneDetailsDialog")
        dialog.showScene(sceneId)
        tryCompare(dialog, "opened", true)
        activate(control(dialog, "sceneDetailsBibleTab"))
        return dialog
    }
    function ids() { return projectController.sceneDetailsSnapshot(sceneId).scene.bibleItemIds }
    function test_keyboardSelectionAndReopen() {
        var dialog = openDialog()
        var selection = control(dialog, "sceneBibleSelect_" + characterId)
        activate(selection)
        tryCompare(selection, "checked", true)
        verify(selection.activeFocus, "选择后焦点必须可继续操作")
        compare(ids().length, 0)
        keyClick(Qt.Key_Space)
        compare(selection.checked, false)
        keyClick(Qt.Key_Space)
        activate(control(dialog, "sceneBibleDetails_" + characterId))
        var description = control(dialog, "sceneBibleDescription_" + characterId)
        verify(description.visible)
        compare(description.textFormat, Text.PlainText)
        verify(description.text.indexOf("外观：蓝色外套") >= 0 && description.text.indexOf("来源：作者笔记") >= 0)
        verify(description.text.indexOf("<b>不是加粗</b>") >= 0)
        waitForRendering(appWindow.contentItem)
        grabImage(appWindow.contentItem).save(documentImportScreenshotPath + ".scene-references.png")
        activate(control(dialog, "applySceneDetails"))
        tryCompare(dialog, "visible", false)
        compare(ids().length, 1)
        compare(ids()[0], characterId)
        projectController.retrySave()
        tryCompare(projectController, "saveStatus", "saved", 5000)
        var path = projectController.currentProjectPath
        verify(projectController.closeProject() && projectController.openProject(path))
        dialog = openDialog()
        compare(control(dialog, "sceneBibleSelect_" + characterId).checked, true)
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
    }
    function test_filterRetainsHiddenSelectionAndCancel() {
        var dialog = openDialog()
        activate(control(dialog, "sceneBibleSelect_" + characterId))
        var search = control(dialog, "sceneBibleSearch")
        search.insert(0, "旧钟楼")
        tryVerify(function() { return control(dialog, "sceneBibleSelect_" + characterId) === null })
        activate(control(dialog, "sceneBibleSelect_" + propId))
        compare(dialog.selectedBibleIds.length, 2)
        search.remove(0, search.length)
        compare(control(dialog, "sceneBibleSelect_" + characterId).checked, true)
        var category = control(dialog, "sceneBibleCategory")
        category.forceActiveFocus(Qt.TabFocusReason)
        keyClick(Qt.Key_Space)
        keyClick(Qt.Key_Down)
        keyClick(Qt.Key_Return)
        compare(category.currentIndex, 1)
        activate(control(dialog, "sceneBibleSelect_" + propId))
        tryCompare(search, "activeFocus", true)
        compare(dialog.selectedBibleIds.length, 1)
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
        compare(ids().length, 0)
        dialog = openDialog()
        compare(dialog.selectedBibleIds.length, 0)
        compare(control(dialog, "sceneBibleSearch").text, "")
        compare(control(dialog, "sceneBibleCategory").currentIndex, 0)
        keyClick(Qt.Key_Escape)
    }
    function test_staleBibleAndDraftRemain() {
        var dialog = openDialog()
        activate(control(dialog, "sceneBibleSelect_" + characterId))
        verify(projectController.updateBibleItem(characterId, "新角色名", "改变说明"))
        dialog.apply()
        verify(dialog.visible && dialog.localError.indexOf("已变化") >= 0)
        compare(dialog.selectedBibleIds.length, 1)
        compare(ids().length, 0)
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
        dialog = openDialog()
        verify(control(dialog, "sceneBibleSelect_" + characterId).text.indexOf("新角色名") >= 0)
        activate(control(dialog, "sceneBibleSelect_" + locationId))
        verify(projectController.removeBibleItem(locationId))
        dialog.apply()
        verify(dialog.visible && dialog.localError.indexOf("已变化") >= 0)
        compare(ids().length, 0)
        keyClick(Qt.Key_Escape)
    }
    function test_crossEpisodeImpactNavigation() {
        var episodeId = projectController.currentEpisodeId
        var snapshot = projectController.sceneDetailsSnapshot(sceneId)
        verify(projectController.updateSceneDetails(snapshot, snapshot.scene.breakdown, [characterId]))
        projectController.retrySave()
        tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.updateBibleItem(characterId, "改名后 <主角>", "新说明"))
        projectController.retrySave()
        tryCompare(projectController, "saveStatus", "saved", 5000)
        var impactId = projectController.storyImpacts.find(item => item.targetType === "scene").id
        verify(projectController.createEpisode("第二集"))
        var button = findVisual(appWindow.contentItem, "openImpactScene_" + impactId)
        verify(button !== null && button.enabled)
        var viewport = findChild(appWindow, "projectPageScroll").contentItem
        var point = button.mapToItem(viewport.contentItem, 0, 0)
        viewport.contentY = Math.max(0, Math.min(viewport.contentHeight - viewport.height, point.y - 20))
        activate(button)
        var dialog = findChild(appWindow, "sceneDetailsDialog")
        tryCompare(dialog, "opened", true)
        compare(projectController.currentEpisodeId, episodeId)
        compare(dialog.baseline.scene.id, sceneId)
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
        verify(projectController.removeScene(sceneId))
        tryCompare(findVisual(appWindow.contentItem, "openImpactScene_" + impactId), "enabled", false)
    }
    function test_emptyChoices() {
        verify(projectController.removeBibleItem(characterId) && projectController.removeBibleItem(locationId)
            && projectController.removeBibleItem(propId))
        var dialog = openDialog()
        compare(dialog.baseline.bibleChoices.length, 0)
        activate(control(dialog, "applySceneDetails"))
        tryCompare(dialog, "visible", false)
        compare(ids().length, 0)
    }
}
